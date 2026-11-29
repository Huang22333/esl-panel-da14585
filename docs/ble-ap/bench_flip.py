# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Send the original photo and a 180° pixel rotation; measure the strip-ACK span."""
import argparse
import asyncio
from pathlib import Path
import time

from bench_indexed4 import panel_id, winrt_parameters
from panel_image_demo import packets, raw_region
from panel_rect_demo import RECT_UUID, SERVICE_UUID, STATUS_UUID
from rect_indexed4 import checked_panel_status


def rotate180(frame):
    if len(frame) != 320*240*2:
        raise ValueError('Expected a 320x240 RGB565 frame')
    rotated = bytearray(len(frame))
    rotated[::2], rotated[1::2] = frame[-2::-2], frame[-1::-2]
    return bytes(rotated)


async def run(args):
    from bleak import BleakClient, BleakScanner

    original = args.frame.read_bytes()
    pictures = (original, rotate180(original))
    strips = [tuple(raw_region(frame, 0, y, 320, 6) for y in range(0, 240, 6)) for frame in pictures]
    device = await BleakScanner.find_device_by_filter(
        lambda d, _: d.address.casefold() == args.address.casefold(), service_uuids=[SERVICE_UUID], timeout=22)
    if device is None:
        raise RuntimeError('Panel not found')
    async with BleakClient(device, timeout=12, winrt={'use_cached_services': False}) as client:
        service = client.services.get_service(SERVICE_UUID)
        if service is None:
            raise RuntimeError('Panel service not found')
        status, rect = (service.get_characteristic(uuid) for uuid in (STATUS_UUID, RECT_UUID))
        if status is None or rect is None:
            raise RuntimeError('Panel status or rectangle characteristic not found')
        if not checked_panel_status(await asyncio.wait_for(client.read_gatt_char(status, use_cached=False), 5), args.id):
            raise RuntimeError('Panel ID mismatch')
        pending = {}
        tx = 0

        def on_ack(_, value):
            ack = checked_panel_status(value, args.id)
            if ack and ack[2] == 0xffff:
                future = pending.get(ack[1])
                if future and not future.done():
                    future.set_result((ack[0], time.perf_counter()))

        with winrt_parameters(client, args.throughput):
            await asyncio.wait_for(client.start_notify(status, on_ack), 5)
            mtu = min(247, rect.max_write_without_response_size+3)
            if mtu != 247:
                raise RuntimeError(f'Expected MTU 247 for comparable results, got {mtu}')
            for mode in args.mode:
                for rotation, regions in zip((0, 180), strips):
                    prepared = []
                    for region in regions:
                        tx += 1
                        prepared.append((tx, tuple(packets(tx, region, mtu, mode == 'lz4'))))
                    compressed = sum(values[0][0] == 0xa4 for _, values in prepared)
                    fragments = sum(len(values) for _, values in prepared)
                    print(f'START {mode} {rotation}deg, {fragments} fragments, {compressed}/40 A4 strips', flush=True)
                    begin = time.perf_counter()
                    stamps = []
                    for key, values in prepared:
                        f = pending[key] = asyncio.get_running_loop().create_future()
                        try:
                            for value in values:
                                await asyncio.wait_for(client.write_gatt_char(rect, value, response=False), 5)
                            result, stamp = await asyncio.wait_for(f, 5)
                            if result != 1:
                                raise RuntimeError(f'Rectangle {key} rejected')
                            stamps.append(stamp)
                        finally:
                            pending.pop(key, None)
                            f.cancel()
                    print(f'DONE {mode} {rotation}deg: total {stamps[-1]-begin:.3f}s, '
                          f'first ACK {stamps[0]-begin:.3f}s, first-to-last ACK {stamps[-1]-stamps[0]:.3f}s', flush=True)
                    await asyncio.sleep(args.hold)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--address', required=True)
    p.add_argument('--id', required=True, type=panel_id)
    p.add_argument('--frame', type=Path, required=True)
    p.add_argument('--mode', choices=('raw', 'lz4'), nargs='+', default=['raw', 'lz4'])
    p.add_argument('--hold', type=float, choices=range(0, 31), default=3)
    p.add_argument('--throughput', action='store_true')
    asyncio.run(run(p.parse_args()))
