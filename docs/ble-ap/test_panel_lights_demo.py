#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Live BLE light demo: verify pin labels and watch dirty-tile refresh on the LCD."""
import argparse
import asyncio
import struct
import time

from panel_client import CONTROL_UUID, STATUS_UUID, SERVICE_UUID, TILE_UUID
from frame_tiles import native_tiles
from panel_stream import TileStream

# Font rows encoded as 5-bit masks. Only glyphs used by the demo are needed.
FONT = {
    '0': (14,17,19,21,25,17,14), '1': (4,12,4,4,4,4,14),
    '2': (14,17,1,2,4,8,31), '3': (30,1,1,14,1,1,30),
    '4': (2,6,10,18,31,2,2), '5': (31,16,16,30,1,1,30),
    '6': (6,8,16,30,17,17,14), '7': (31,1,2,4,8,8,8),
    '8': (14,17,17,14,17,17,14), '9': (14,17,17,15,1,2,12),
    'A': (14,17,17,31,17,17,17), 'B': (30,17,17,30,17,17,30),
    'C': (14,17,16,16,16,17,14), 'D': (30,17,17,17,17,17,30),
    'E': (31,16,16,30,16,16,31), 'G': (14,17,16,23,17,17,14),
    'H': (17,17,17,31,17,17,17), 'I': (14,4,4,4,4,4,14),
    'K': (17,18,20,24,20,18,17), 'L': (16,16,16,16,16,16,31),
    'N': (17,25,21,19,17,17,17), 'O': (14,17,17,17,17,17,14),
    'P': (30,17,17,30,16,16,16), 'R': (30,17,17,30,20,18,17),
    'S': (15,16,16,14,1,1,30), 'T': (31,4,4,4,4,4,4),
    'U': (17,17,17,17,17,17,14), 'Y': (17,17,10,4,4,4,4),
    '%': (25,25,2,4,8,19,19), '_': (0,0,0,0,0,0,31),
    ' ': (0,)*7,
}
CHANNELS = (
    ('BACKLIGHT', 'P2_3', 0x07ff), ('RED', 'P0_2', 0xf986),
    ('GREEN', 'P2_5', 0x57eb), ('BLUE', 'P2_9', 0x5dff),
)


def render(channel, level, finished=False, *, fine=False):
    name, pin, accent = CHANNELS[channel]
    frame = bytearray(struct.pack('>H', 0x0842) * (320 * 240))

    def rect(x, y, w, h, color):
        row = struct.pack('>H', color) * w
        for yy in range(y, y+h):
            at = (yy*320+x)*2
            frame[at:at+len(row)] = row

    def text(value, x, y, scale, color):
        for ch in value:
            for r, bits in enumerate(FONT[ch]):
                for col in range(5):
                    if bits & (16 >> col):
                        rect(x+col*scale, y+r*scale, scale, scale, color)
            x += 6*scale

    rect(16, 32, 288, 2, accent)
    text('LIGHT TEST', 16, 12, 2, 0xce79)
    text('DONE' if finished else name, 16, 51, 3, accent)
    text('RESTORED' if finished else pin, 16, 81, 2, 0xce79)
    if not finished:
        text(f'{level:3d}%', 16, 108, 4, 0xffff)
        rect(16, 152, 288, 12, 0x3186)
        if not fine:
            rect(16, 152, 288*level//100, 12, accent)
    text('BLE PARTIAL UPDATE', 16, 202, 2, 0xce79)
    return frame


async def demo(args):
    from bleak import BleakClient, BleakScanner
    d = await BleakScanner.find_device_by_filter(
        lambda device, adv: device.address.casefold() == args.address.casefold(),
        service_uuids=[SERVICE_UUID], timeout=args.timeout)
    if d is None:
        raise SystemExit('Panel not found')
    import sys
    opts = {'winrt': {'use_cached_services': False}} if sys.platform == 'win32' else {}
    async with BleakClient(d, timeout=args.timeout, **opts) as client:
        svc = client.services.get_service(SERVICE_UUID)
        if svc is None:
            raise SystemExit('Panel service missing')
        ctrl, tile, status = (svc.get_characteristic(u) for u in (CONTROL_UUID,TILE_UUID,STATUS_UUID))
        if ctrl is None or tile is None or status is None:
            raise SystemExit('Controls characteristic missing: board needs the controls firmware (Flash or RAM)')

        async def read(ch):
            return bytes(await asyncio.wait_for(client.read_gatt_char(ch, use_cached=False), args.timeout))

        async def write(ch, data, response):
            await asyncio.wait_for(client.write_gatt_char(ch, data, response=response), args.timeout)

        info = await read(status)
        if len(info) != 12 or info[0] != 1 or info[2:8] != args.id:
            raise SystemExit('Board status or identity mismatch; nothing changed')
        original = await read(ctrl)
        if len(original) != 5 or original[0] != 1 or max(original[1:]) > 100:
            raise SystemExit('Unrecognized light state; nothing changed')
        stream = TileStream(info[2:8])
        await asyncio.wait_for(client.start_notify(status, stream.on_ack), args.timeout)
        mtu = min(247, tile.max_write_without_response_size + 3)
        command = mtu >= 141
        previous = None

        async def draw(channel, level, finished=False):
            nonlocal previous
            current = tuple(native_tiles(render(channel, level, finished, fine=args.backlight_fine)))
            dirty = ((i, '', pixels) for i, pixels in enumerate(current)
                     if previous is None or previous[i] != pixels)
            return_stats = await stream.send(dirty, lambda p: write(tile, p, not command), lambda: read(status),
                                             mtu=mtu, window=8 if command else 1, notify=True,
                                             timeout=args.timeout, progress=lambda *_: None)
            previous = current
            return return_stats

        try:
            await write(ctrl, bytes((2, 100)), True)
            await write(ctrl, bytes((3, 0, 0, 0)), True)
            if args.backlight_fine:
                levels = (100, 95, 90, 85, 80, 85, 90, 95, 100,
                          80, 70, 60, 50, 40, 30, 20, 10, 5, 1, 0, 1, 10, 50, 100)
                for step, level in enumerate(levels, 1):
                    await draw(0, level)
                    if level == 0:
                        await asyncio.sleep(1)  # Show 0% before switching off.
                    await write(ctrl, bytes((2, level)), True)
                    if await read(ctrl) != bytes((1, level, 0, 0, 0)):
                        raise RuntimeError('Light readback does not match requested state')
                    capped = min(level, 70)
                    ticks = 400 + ((capped - 1) * 400 + 49) // 99 if capped else 0
                    print(f'{step:02}/{len(levels)} | input {level:3} | configured duty {ticks/8:6.2f}%', flush=True)
                    await asyncio.sleep(args.hold)
                return
            for channel, (name, pin, _) in enumerate(CHANNELS[:1] if args.backlight_probe else CHANNELS):
                if channel:
                    await write(ctrl, bytes((2, 100)), True)
                levels = ((100, 65, 60, 55, 50, 45, 40, 45, 50, 55, 60, 65, 100)
                          if args.backlight_probe else (100, 80, 60, 40, 20, 10, 0))
                for level in levels:
                    t = time.monotonic()
                    stats = await draw(channel, level)
                    draw_ms = (time.monotonic()-t)*1000
                    if not channel and not level:
                        # Let the observer read 0% before the LCD goes dark.
                        await asyncio.sleep(0.5)
                    rgb = [level if channel == i else 0 for i in (1,2,3)]
                    off = bytes((2, level)) if not channel else bytes((3, *rgb))
                    await write(ctrl, off, True)
                    expected = bytes((1, level if not channel else 100, *rgb))
                    if await read(ctrl) != expected:
                        raise RuntimeError('Light readback does not match requested state')
                    print(f'{name:9} {pin:4} {level:3}% | {stats.tiles:3} tiles {draw_ms:5.0f} ms', flush=True)
                    await asyncio.sleep(args.hold)
            await draw(0, 0, finished=True)
        finally:
            if client.is_connected:
                await write(ctrl, bytes((2, original[1])), True)
                await write(ctrl, b'\x03' + original[2:], True)
                if await read(ctrl) != original:
                    raise RuntimeError('Unable to confirm restoration of light settings')
                print('Original light settings restored', flush=True)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--address', required=True, help='BLE address from scan')
    p.add_argument('--id', required=True, help='six-byte board ID')
    p.add_argument('--hold', type=float, default=1.5, help='seconds to hold each brightness')
    modes = p.add_mutually_exclusive_group()
    modes.add_argument('--backlight-probe', action='store_true', help='sweep backlight near 40–65 percent down and up; RGB stays off')
    modes.add_argument('--backlight-fine', action='store_true', help='show each backlight setting on screen (requires the 20 kHz firmware for the printed duty estimates)')
    p.add_argument('--timeout', type=int, default=15)
    args = p.parse_args()
    try:
        args.id = bytes.fromhex(args.id.replace(':', ''))
    except ValueError:
        p.error('--id must be hexadecimal')
    if len(args.id) != 6 or not 0 < args.hold <= 60 or args.timeout < 1:
        p.error('expected a six-byte ID, 0 < hold <= 60, and a positive timeout')
    asyncio.run(demo(args))


if __name__ == '__main__':
    main()
