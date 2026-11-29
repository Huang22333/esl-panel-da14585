# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Compare A2 RGB565 and A5 indexed4 rectangles on one BLE connection."""
import argparse
import asyncio
from contextlib import contextmanager
import math
import statistics
import struct
import sys
import time

from panel_rect_demo import RECT_UUID, SERVICE_UUID, STATUS_UUID
from rect_indexed4 import (
    INDEXED4, MAX_PAYLOAD, MAX_VALUE_LENGTH, RAW, RECT_ACK_INDEX,
    checked_panel_status, indexed4_capacity, indexed4_payload, rectangle_values, validate_region,
)

PALETTE = (0xF800, 0x07E0, 0x001F, 0xFFDF)


def sample_payloads(width, height, sample):
    """Generate the exact same four-color pattern for both encodings."""
    indices = bytes((x // 8 + 3 * (y // 4) + sample) % 4
                    for y in range(height) for x in range(width))
    if len(set(indices)) < 4:
        indices = bytes((position + sample) % 4 for position in range(width * height))
    colors = tuple(struct.pack('>H', color) for color in PALETTE)
    return {RAW: b''.join(colors[i] for i in indices),
            INDEXED4: indexed4_payload(width, height, PALETTE, indices)}


def mode_order(sample):
    return (RAW, INDEXED4) if sample % 2 == 0 else (INDEXED4, RAW)


@contextmanager
def winrt_parameters(client, throughput):
    """Observe Win11 parameters and keep an optional request alive until exit."""
    if sys.platform != 'win32':
        if throughput:
            raise RuntimeError('--throughput requires Windows 11 and Bleak WinRT')
        yield
        return

    device = token = preference = None

    def report(sender, _):
        try:
            params = sender.get_connection_parameters()
            print(f'WinRT actual: interval={params.connection_interval * 1.25:g} ms, '
                  f'latency={params.connection_latency}', flush=True)
        except (AttributeError, OSError, RuntimeError) as exc:
            print(f'WinRT actual parameters unavailable: {exc}', flush=True)

    try:
        try:
            # Like fwB/peripheral/bench_winrt.py: no second GATT session.
            device = client._backend._requester
            token = device.add_connection_parameters_changed(report)
            report(device, None)
        except (AttributeError, OSError, RuntimeError) as exc:
            print(f'WinRT parameter observation unavailable: {exc}', flush=True)
        if throughput:
            try:
                from winrt.windows.devices.bluetooth import BluetoothLEPreferredConnectionParameters
                params = BluetoothLEPreferredConnectionParameters.throughput_optimized
                preference = device.request_preferred_connection_parameters(params)
                if preference is None:
                    raise RuntimeError('no WinRT request handle returned')
            except (ImportError, AttributeError, OSError, RuntimeError) as exc:
                raise RuntimeError(f'Cannot request Windows 11 ThroughputOptimized: {exc}') from exc
            print(f'WinRT requested ThroughputOptimized: {params.min_connection_interval * 1.25:g}-'
                  f'{params.max_connection_interval * 1.25:g} ms', flush=True)
        yield
    finally:
        try:
            if token is not None:
                device.remove_connection_parameters_changed(token)
        finally:
            if preference is not None:
                preference.close()


def summarize(name, samples):
    timings = sorted(ms for ms, _, _ in samples)
    p95 = timings[(95 * len(timings) + 99) // 100 - 1]
    print(f'{name}: n={len(timings)}, median={statistics.median(timings):.1f} ms, p95={p95:.1f} ms, '
          f'max={timings[-1]:.1f} ms; {sum(n for _, n, _ in samples)} fragments, '
          f'{sum(n for _, _, n in samples)} GATT value bytes total', flush=True)


async def run(args):
    from bleak import BleakClient, BleakScanner

    device = await BleakScanner.find_device_by_filter(
        lambda d, _: d.address.casefold() == args.address.casefold(),
        service_uuids=[SERVICE_UUID], timeout=18,
    )
    if device is None:
        raise RuntimeError('Selected address not found in panel service advertisements')
    async with BleakClient(device, timeout=12, winrt={'use_cached_services': False}) as client:
        service = client.services.get_service(SERVICE_UUID)
        if service is None:
            raise RuntimeError('Panel service missing; no pixels sent')
        status = service.get_characteristic(STATUS_UUID)
        rect = service.get_characteristic(RECT_UUID)
        if status is None or not {'read', 'notify'}.issubset(status.properties):
            raise RuntimeError('Readable and notifiable status characteristic required; no pixels sent')
        if rect is None or not {'read', 'write-without-response'}.issubset(rect.properties):
            raise RuntimeError('Readable and command-writable rectangle characteristic required; no pixels sent')

        async def read(characteristic):
            return bytes(await asyncio.wait_for(client.read_gatt_char(characteristic, use_cached=False), args.timeout))

        current_status = checked_panel_status(await read(status), args.id)
        if current_status is None:
            raise RuntimeError('Unexpected status format or panel identity mismatch; no pixels sent')
        width, height = args.size
        capacity = indexed4_capacity(await read(rect))
        indexed_size = 8 + (width * height + 3) // 4
        if indexed_size > capacity:
            raise RuntimeError(f'Indexed4 rectangle needs {indexed_size} bytes, but panel advertises {capacity}')

        pending = {}

        def on_ack(_, value):
            ack = checked_panel_status(value, args.id)
            if ack is not None:
                code, txid, index = ack
                future = pending.get(txid)
                if index == RECT_ACK_INDEX and future is not None and not future.done():
                    future.set_result((code, time.perf_counter()))

        with winrt_parameters(client, args.throughput):
            await asyncio.wait_for(client.start_notify(status, on_ack), args.timeout)
            # Cap the GATT *value* length (not MTU), using the same limit for both paths.
            value_length = min(args.value_length, rect.max_write_without_response_size)
            if value_length < 20:
                raise RuntimeError(f'Rectangle header needs a 20-byte GATT value; available {value_length}')
            x, y = args.origin
            print(f'Panel {args.id.hex(":").upper()}; indexed4 capacity {capacity}; native '
                  f'{width}x{height} at ({x},{y}); GATT value limit {value_length}; '
                  f'{args.count} pairs; hold {args.hold:g} s; '
                  f'WinRT preference {"throughput" if args.throughput else "default"}', flush=True)
            next_tx = 1

            async def send(opcode, payload, *, corrupt=False):
                nonlocal next_tx
                # Avoid matching last status or reusing a transaction ID in this run.
                if next_tx == current_status[1]:
                    next_tx += 1
                txid = next_tx
                next_tx += 1
                values = tuple(rectangle_values(opcode, txid, x, y, width, height,
                                                payload, value_length, corrupt_crc=corrupt))
                future = pending[txid] = asyncio.get_running_loop().create_future()
                started = time.perf_counter()
                fragments = gatt_bytes = 0
                try:
                    for value in values:
                        await asyncio.wait_for(client.write_gatt_char(rect, value, response=False), args.timeout)
                        fragments += 1
                        gatt_bytes += len(value)
                        if future.done():
                            break
                    code, acknowledged = await asyncio.wait_for(future, args.timeout)
                except TimeoutError as exc:
                    raise RuntimeError(f'Opcode 0x{opcode:02X}, transaction {txid}: write or ACK timed out') from exc
                finally:
                    del pending[txid]
                    future.cancel()
                expected = 2 if corrupt else 1
                if code != expected:
                    raise RuntimeError(f'Opcode 0x{opcode:02X}, transaction {txid}: expected ACK {expected}, got {code}')
                if fragments != len(values):
                    raise RuntimeError(f'Transaction {txid}: ACK arrived before the final fragment')
                return (acknowledged - started) * 1000, fragments, gatt_bytes

            if args.corrupt_crc:
                await send(INDEXED4, sample_payloads(width, height, 0)[INDEXED4], corrupt=True)
                print('A5 invalid CRC rejected (ACK 2), excluded from timings', flush=True)
                await asyncio.sleep(args.hold)

            results = {RAW: [], INDEXED4: []}
            for sample in range(args.count):
                payloads = sample_payloads(width, height, sample)
                for opcode in mode_order(sample):
                    payload = payloads[opcode]
                    ms, fragments, gatt_bytes = measurement = await send(opcode, payload)
                    results[opcode].append(measurement)
                    print(f'Pair {sample + 1:03d} {opcode:02X}: {ms:7.1f} ms; {len(payload):4d} payload bytes; '
                          f'{fragments:3d} fragments; {gatt_bytes:4d} GATT value bytes', flush=True)
                    await asyncio.sleep(args.hold)
            summarize('A2 raw RGB565', results[RAW])
            summarize('A5 indexed4', results[INDEXED4])


def panel_id(text):
    try:
        value = bytes.fromhex(text.replace(':', ''))
    except ValueError:
        value = b''
    if len(value) != 6:
        raise argparse.ArgumentTypeError('expected a six-byte hex panel ID')
    return value


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--address', required=True, help='target address from the BLE scan')
    parser.add_argument('--id', required=True, type=panel_id, help='expected six-byte panel ID')
    parser.add_argument('--count', type=int, default=20, help='number of A2/A5 pairs (default 20)')
    parser.add_argument('--size', nargs=2, type=int, metavar=('WIDTH', 'HEIGHT'), default=(64, 32),
                        help='native rectangle dimensions (default 64 32; raw must fit 4096 bytes)')
    parser.add_argument('--origin', nargs=2, type=int, metavar=('X', 'Y'), default=(0, 0),
                        help='native rectangle origin (default 0 0)')
    parser.add_argument('--hold', type=float, default=0.25, help='pause after each transfer, seconds (default 0.25)')
    parser.add_argument('--timeout', type=float, default=5, help='per-operation/ACK timeout, seconds (default 5)')
    parser.add_argument('--value-length', type=int, default=MAX_VALUE_LENGTH, metavar='BYTES',
                        help='cap GATT value length at 20..244 (default 244)')
    parser.add_argument('--throughput', action='store_true', help='request Win11 ThroughputOptimized on this link')
    parser.add_argument('--corrupt-crc', action='store_true', help='first verify A5 rejects an intentionally bad CRC')
    args = parser.parse_args(argv)
    if not 1 <= args.count <= 1000:
        parser.error('--count must be 1..1000')
    if not math.isfinite(args.hold) or args.hold < 0 or not math.isfinite(args.timeout) or args.timeout <= 0:
        parser.error('--hold must be finite/non-negative; --timeout must be finite/positive')
    if not 20 <= args.value_length <= MAX_VALUE_LENGTH:
        parser.error('--value-length must be 20..244 bytes')
    if args.throughput and sys.platform != 'win32':
        parser.error('--throughput requires Windows 11 and Bleak WinRT')
    try:
        validate_region(*args.origin, *args.size)
    except ValueError as exc:
        parser.error(str(exc))
    if args.size[0] * args.size[1] * 2 > MAX_PAYLOAD:
        parser.error('A2 requires width × height × 2 <= 4096 bytes; rectangle splitting is not used')
    return args


if __name__ == '__main__':
    try:
        asyncio.run(run(parse_args()))
    except (ValueError, RuntimeError, OSError, TimeoutError, ImportError) as exc:
        raise SystemExit(str(exc)) from None
