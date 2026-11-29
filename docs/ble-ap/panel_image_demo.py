# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Benchmark RGB565 stripes and demonstrate ordered mono / RGB565 compositing."""
import argparse
import asyncio
from collections import deque
from pathlib import Path
import statistics
import struct
import time
import zlib

from frame_tiles import FRAME_BYTES, native_tiles
from panel_client import CONTROL_UUID, SERVICE_UUID, STATUS_UUID, TILE_UUID
from panel_load_overlay import DASHBOARD, HISTORY, LOADS, dashboard_regions, dashboard_values, load_region
from panel_rect_demo import RECT_UUID, BG, FG, X, Y, W, H, mask
from panel_stream import TileStream
from rect_lz4 import compress


def raw_region(frame, x, y, w, h):
    """Landscape RGB565 source crop -> native ST7789 pixel order."""
    assert 0 <= x < x+w <= 320 and 0 <= y < y+h <= 240 and 2*w*h <= 4096
    offsets = ((yy*320 + xx)*2 for xx in range(x, x+w) for yy in range(y+h-1, y-1, -1))
    return 0xa2, 240-y-h, x, h, w, 0, 0, b''.join(frame[i:i+2] for i in offsets)


def packets(tx, region, mtu, compressed=False):
    op, x, y, w, h, bg, fg, data = region
    crc = zlib.crc32(data)
    if compressed and op == 0xa2:
        candidate = compress(data)
        if len(candidate) < len(data):
            op, bg, data = 0xa4, len(candidate), candidate
    header = struct.pack('<B7HI', op, tx, x, y, w, h, bg, fg, crc)
    limit = mtu-3
    at = limit-len(header)
    if at < 1:
        raise ValueError('Rectangle protocol requires ATT MTU >= 23')
    yield header + data[:at]
    for offset in range(at, len(data), limit-5):
        yield struct.pack('<BHH', 0xa1, tx, offset) + data[offset:offset+limit-5]


async def run(args):
    from bleak import BleakClient, BleakScanner
    frame = args.frame.read_bytes()
    if len(frame) != FRAME_BYTES:
        raise SystemExit(f'Expected {FRAME_BYTES} bytes of landscape RGB565')
    alternate = args.alternate.read_bytes() if args.alternate else None
    if alternate is not None and len(alternate) != FRAME_BYTES:
        raise SystemExit(f'Expected {FRAME_BYTES} bytes in the alternate RGB565 frame')
    device = await BleakScanner.find_device_by_filter(lambda d, _: d.address.casefold() == args.address.casefold(),
                                                       service_uuids=[SERVICE_UUID], timeout=18)
    if device is None:
        raise SystemExit('Target not found')
    async with BleakClient(device, timeout=12, winrt={'use_cached_services': False}) as client:
        service = client.services.get_service(SERVICE_UUID)
        if service is None:
            raise SystemExit('Panel service missing')
        status, tile, rect, control = (service.get_characteristic(u) for u in (STATUS_UUID, TILE_UUID, RECT_UUID, CONTROL_UUID))
        if None in (status, tile, rect, control):
            raise SystemExit('Expected rectangle demo firmware and control characteristic')

        async def read():
            return bytes(await asyncio.wait_for(client.read_gatt_char(status, use_cached=False), 5))

        async def write(ch, data, response=False):
            await asyncio.wait_for(client.write_gatt_char(ch, data, response=response), 5)

        board = (await read())[2:8]
        if board != bytes.fromhex(args.id.replace(':', '')) or len(board) != 6:
            raise SystemExit('Board identity mismatch')
        legacy = TileStream(board)
        pending = {}
        queue = deque()
        next_id = 30000

        def on_ack(sender, ack):
            legacy.on_ack(sender, ack)
            if len(ack) != 12 or ack[0] != 1 or ack[2:8] != board:
                return
            tx, index = struct.unpack_from('<HH', ack, 8)
            f = pending.get(tx)
            if index == 0xffff and f is not None and not f.done():
                f.set_result(ack[1])

        await asyncio.wait_for(client.start_notify(status, on_ack), 5)
        mtu = min(247, rect.max_write_without_response_size + 3)
        window = args.window if args.window is not None else 1
        print(f'ATT MTU {mtu}; rectangle window {window}', flush=True)

        async def send_regions(regions, compressed=False, *, verbose=True, pace=False):
            nonlocal next_id
            prep_started = time.monotonic()
            prepared = [(first, tuple(packets(first, r, mtu, compressed)))
                        for first, r in enumerate(regions, next_id)]
            next_id += len(prepared)
            started = time.monotonic()
            prep_time = started - prep_started
            write_time = 0.0
            count = writes = 0

            async def retire():
                tx = queue.popleft()
                try:
                    result = await asyncio.wait_for(pending[tx], 3)
                except TimeoutError:
                    raise RuntimeError(f'Rectangle {tx}: missing completion confirmation') from None
                finally:
                    pending.pop(tx)
                if result != 1:
                    raise RuntimeError(f'Rectangle {tx}: board rejected pixel data ({result})')

            try:
                for tx, values in prepared:
                    if len(queue) >= window:
                        await retire()
                    queue.append(tx)
                    pending[tx] = asyncio.get_running_loop().create_future()
                    t = time.monotonic()
                    for i, packet in enumerate(values):
                        if pace and window == 1 and i and i % 4 == 0:
                            await asyncio.sleep(0.03)
                        if any(f.done() and f.result() != 1 for f in pending.values()):
                            raise RuntimeError('Board rejected queued rectangle')
                        # End every batch of at most four fragments with an ATT response.
                        # Unlike a sleep, this waits for the board to process the batch.
                        barrier = window == 2 and ((i + 1) % 4 == 0 or i + 1 == len(values))
                        await write(rect, packet, response=barrier)
                        writes += 1
                    write_time += time.monotonic()-t
                    count += 1
                while queue:
                    await retire()
                elapsed = time.monotonic() - started
                if verbose:
                    print(f'v2: {count} rectangles, {writes} fragments, {elapsed:.3f}s; '
                          f'packet prep {prep_time:.3f}s; write API {write_time:.3f}s', flush=True)
                return elapsed, writes
            finally:
                for future in pending.values():
                    future.cancel()
                pending.clear()
                queue.clear()

        if args.dashboard:
            print('Uploading backdrop once:', flush=True)
            await send_regions((raw_region(frame, 0, y, 320, 6) for y in range(0, 240, 6)), compressed=True)
            histories = [deque(maxlen=HISTORY) for _ in DASHBOARD]
            latencies = []
            deadline_misses = 0
            next_tick = time.monotonic()
            for i in range(args.samples):
                await asyncio.sleep(max(0, next_tick - time.monotonic()))
                started = time.monotonic()
                values = dashboard_values(i)
                for history, value in zip(histories, values, strict=True):
                    history.append(value)
                _, writes = await send_regions(dashboard_regions(values, histories), verbose=False)
                finished = time.monotonic()
                ms = (finished - started) * 1000
                latencies.append(ms)
                next_tick += 1.0
                if finished > next_tick:
                    deadline_misses += 1
                    next_tick = finished + 1.0
                cpu, gpu, ram, net = values
                print(f'Dash {i+1:02}/{args.samples} | CPU {cpu}% GPU {gpu}% RAM {ram}% NET {net} MB/s | '
                      f'{ms:.1f} ms | 4 ACKs / {writes} fragments', flush=True)
            p95 = sorted(latencies)[(95 * len(latencies) + 99) // 100 - 1]
            print(f'Dash summary: {len(latencies)} rounds, {4*len(latencies)} ACKs; '
                  f'min {min(latencies):.1f} ms; median {statistics.median(latencies):.1f} ms; '
                  f'P95 {p95:.1f} ms; max {max(latencies):.1f} ms; {deadline_misses} late at 1 Hz', flush=True)
            return

        if args.load_demo:
            print('Uploading backdrop once:', flush=True)
            await send_regions((raw_region(frame, 0, y, 320, 6) for y in range(0, 240, 6)), compressed=True)
            sizes = ((160, 112), (256, 128)) if args.load_stress else ((104, 72),)
            for size in sizes:
                label = f'{size[0]}x{size[1]}'
                print(f'CPU SIM {label}: starting {args.samples} updates at 1 Hz', flush=True)
                history = deque(maxlen=HISTORY)
                latencies = []
                deadline_misses = 0
                next_tick = time.monotonic()
                for i in range(args.samples):
                    await asyncio.sleep(max(0, next_tick - time.monotonic()))
                    value = LOADS[i % len(LOADS)]
                    history.append(value)
                    elapsed, writes = await send_regions((load_region(value, history, size),),
                                                         verbose=False, pace=args.load_stress)
                    latencies.append(elapsed * 1000)
                    finished = time.monotonic()
                    next_tick += 1.0
                    if finished > next_tick:
                        deadline_misses += 1
                        next_tick = finished + 1.0  # Never queue stale updates or burst to catch up.
                    print(f'CPU SIM {label} {i+1:02}/{args.samples}: {value:3d}% | '
                          f'{elapsed*1000:6.1f} ms | {writes} fragments', flush=True)
                p95 = sorted(latencies)[(95 * len(latencies) + 99) // 100 - 1]
                print(f'CPU SIM {label} summary: {len(latencies)} ACKs; min {min(latencies):.1f} ms; '
                      f'median {statistics.median(latencies):.1f} ms; P95 {p95:.1f} ms; '
                      f'max {max(latencies):.1f} ms; {deadline_misses} late at 1 Hz', flush=True)
                if size != sizes[-1]:
                    await asyncio.sleep(max(0, next_tick - time.monotonic()))
            return

        if alternate is not None:
            frames = (frame, alternate)
            regions = [tuple(raw_region(f, 0, y, 320, 6) for y in range(0, 240, 6)) for f in frames]
            for i in range(args.cycles * 2):
                print(f'Image {i % 2 + 1}: {i + 1}/{args.cycles * 2}', flush=True)
                await send_regions(regions[i % 2], compressed=True)
                if i + 1 < args.cycles * 2:
                    await asyncio.sleep(args.hold)
            return

        if args.baseline:
            await write(control, b'\x01', True)
            data = tuple(native_tiles(frame))
            started = time.monotonic()
            stats = await legacy.send(((i, '', p) for i, p in enumerate(data)), lambda p: write(tile, p), read,
                                      mtu=min(247, tile.max_write_without_response_size+3), window=8, notify=True,
                                      timeout=5, progress=lambda *_: None)
            print(f'v1: {stats.tiles} tiles, {stats.fragments} fragments, {time.monotonic()-started:.3f}s; fallback reads {stats.fallback_reads}', flush=True)
        await write(control, b'\x01', True)
        if not args.mixed:
            stripes = tuple(raw_region(frame, 0, y, 320, 6) for y in range(0, 240, 6))
            if args.diagnose:
                print('RX + CRC + ACK, no LCD:', flush=True)
                await send_regions((0xa3, *region[1:]) for region in stripes)
                print('Same payload, RX + CRC + LCD + ACK:', flush=True)
            await send_regions(stripes)
            if args.compress:
                print('Same pixels, lossless LZ4 or raw fallback:', flush=True)
                await send_regions(stripes, compressed=True)
        else:
            # Two-color backdrop, then a true-color photo over its right side.
            bands = [(0xa0, 240-y-24, 0, 24, 320, 0x1084, 0x294a, bytes([0xcc])*960)
                     for y in range(0, 240, 24)]
            numeral = (0xa0, 240-Y-H, X-96, H, W, BG, FG, mask(42))
            await send_regions([*bands, numeral])
            await send_regions(raw_region(frame, 104, y, 192, min(10, 192-y)) for y in range(24, 192, 10))


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--address', required=True)
    p.add_argument('--id', required=True)
    p.add_argument('--frame', type=Path, required=True)
    p.add_argument('--window', type=int, choices=(1, 2), help='override the mode-specific rectangle window')
    p.add_argument('--baseline', action='store_true', help='time the legacy path in the same connection first')
    p.add_argument('--mixed', action='store_true', help='show mono background and a true-color photo crop')
    p.add_argument('--compress', action='store_true', help='also compare lossless compressed stripes')
    p.add_argument('--diagnose', action='store_true', help='compare verified receive-only and normal drawing')
    p.add_argument('--alternate', type=Path, help='alternate with a second RGB565 frame using lossless stripes')
    p.add_argument('--load-demo', action='store_true', help='upload the backdrop once, then show a simulated 1 Hz CPU widget')
    p.add_argument('--dashboard', action='store_true', help='stress four simulated monitoring cards at 1 Hz')
    p.add_argument('--load-stress', action='store_true', help='with --load-demo, test 160x112 and 256x128 at 1 Hz')
    p.add_argument('--samples', type=int, choices=range(1, 601), default=30, metavar='1..600')
    p.add_argument('--cycles', type=int, choices=range(1, 21), default=3)
    p.add_argument('--hold', type=float, default=2.0, help='seconds to hold each completed image')
    args = p.parse_args()
    if not 0 <= args.hold <= 60:
        p.error('--hold must be between 0 and 60 seconds')
    if args.dashboard and (args.alternate or args.load_demo or args.baseline or args.mixed or args.diagnose or args.compress):
        p.error('--dashboard cannot be combined with other demo or benchmark modes')
    if args.alternate and (args.baseline or args.mixed or args.diagnose or args.compress or args.load_demo):
        p.error('--alternate cannot be combined with the load demo or benchmark modes')
    if args.load_stress and not args.load_demo:
        p.error('--load-stress requires --load-demo')
    if args.load_demo and (args.baseline or args.mixed or args.diagnose or args.compress):
        p.error('--load-demo cannot be combined with benchmark modes')
    asyncio.run(run(args))
