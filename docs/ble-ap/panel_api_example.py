# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Examples for DA14585 dual-boot ESL-Panel. Default command does not write pixels."""
import argparse
import asyncio
import binascii
from pathlib import Path
import struct
import zlib

from rect_lz4 import compress


def uuid(n):
    return f'8d31a865-ea91-456f-92a3-97e2db49{n:04x}'


def tile_packets(tx, index, pixels, limit):
    crc = binascii.crc_hqx(pixels, 0xffff)
    for at in range(0, len(pixels), limit-10):
        yield struct.pack('<B4HB', 0xa1, index, tx, at, crc, 0) + pixels[at:at+limit-10]


def rect_packets(tx, op, xywh, body, limit, *, bg=0, fg=0, crc_body=None):
    first = limit-19
    yield struct.pack('<B7HI', op, tx, *xywh, bg, fg,
                      zlib.crc32(body if crc_body is None else crc_body)) + body[:first]
    for at in range(first, len(body), limit-5):
        yield struct.pack('<BHH', 0xa1, tx, at) + body[at:at+limit-5]


def config_packets(ms, limit):
    body = struct.pack('<H', ms) + b' '*20
    yield struct.pack('<BBHI', 1, 2, len(body), zlib.crc32(body))
    yield b'\x02\x00'
    for at in range(0, len(body), limit-3):
        yield struct.pack('<BH', 3, at) + body[at:at+limit-3]
    yield b'\x04'


def image_packets(body, limit):
    if len(body) != 153600:
        raise ValueError('Expected exactly 153600 bytes of raw landscape RGB565')
    yield struct.pack('<BII', 0x10, len(body), zlib.crc32(body))
    for sector in range(38):
        yield bytes((0x11, sector))
    for at in range(0, len(body), limit-5):
        yield struct.pack('<BI', 0x12, at) + body[at:at+limit-5]
    yield b'\x13'


async def run(a):
    from bleak import BleakClient, BleakScanner

    device = await BleakScanner.find_device_by_filter(
        lambda d, _: d.address.casefold() == a.address.casefold(), service_uuids=[uuid(1)], timeout=20)
    if device is None:
        raise RuntimeError('Panel not advertising at the requested address')
    async with BleakClient(device, timeout=12) as client:
        async def read(n):
            return bytes(await asyncio.wait_for(client.read_gatt_char(uuid(n), use_cached=False), 8))

        async def write(n, value, response=True):
            await asyncio.wait_for(client.write_gatt_char(uuid(n), value, response=response), 15)

        state = await read(3)
        if len(state) != 12 or state[0] != 1:
            raise RuntimeError('Unexpected status version')
        board = state[2:8]
        print('Board ID:', board.hex(':').upper(), 'status:', state.hex(' '))
        if a.id is not None and board != a.id:
            raise RuntimeError('Board identity mismatch; nothing written')
        if a.action == 'info':
            print('Control:', (await read(5)).hex(' '), 'rectangle capabilities:', (await read(6)).hex(' '))
            return
        if a.action == 'lights':
            await write(5, bytes((2, a.backlight)))
            await write(5, bytes((3, *a.rgb)))
            print('Control:', (await read(5)).hex(' '))
            return
        if a.action == 'clear':
            await write(5, b'\x01')
            return
        if a.action in ('boot-time', 'upload'):
            # Validate local input before opening the configuration page. Use
            # default-MTU writes unless the writer has verified a larger limit.
            values = (config_packets(a.ms, a.asset_value) if a.action == 'boot-time' else
                      image_packets(a.image.read_bytes(), a.asset_value))
            first = next(values)
            await write(4, b'\x05')
            code = (await asyncio.to_thread(input, 'Enter the 4-digit code shown on the panel: ')).strip()
            if len(code) != 4 or not code.isascii() or not code.isdigit():
                raise ValueError('Expected exactly four ASCII decimal digits')
            await write(4, struct.pack('<BH', 0, int(code)))
            await write(4, first)
            for v in values:
                await write(4, v)
            print('Committed; reconnect or reboot to verify.')
            return

        char = client.services.get_characteristic(uuid(2 if a.action == 'tile' else 6))
        if char is None:
            raise RuntimeError('Pixel characteristic unavailable')
        limit = min(244, char.max_write_without_response_size)
        if limit < 20:
            raise RuntimeError('GATT value limit is too small')
        tx = (int.from_bytes(state[8:10], 'little') % 65535) + 1
        expected_index = 0 if a.action == 'tile' else 0xffff
        done = asyncio.get_running_loop().create_future()

        def on_status(_, value):
            if len(value) == 12 and value[0] == 1 and value[2:8] == board and not done.done():
                if struct.unpack_from('<HH', value, 8) == (tx, expected_index):
                    done.set_result(value[1])

        if a.action == 'tile':
            values = tile_packets(tx, 0, b'\xf8\x00'*256, limit)
        else:
            # Native (x,y,width,height); place near center, not landscape coordinates.
            geom = (104, 128, 32, 64)
            if a.action == 'mono':
                values = rect_packets(tx, 0xa0, geom, b'\xf0'*256, limit, bg=0x0842, fg=0x07ff)
            elif a.action == 'indexed4':
                caps = await read(6)
                if len(caps) != 4 or caps[0] != 1 or not (caps[1] & 1) or int.from_bytes(caps[2:], 'little') < 520:
                    raise RuntimeError('Panel lacks the required A5 capability')
                body = struct.pack('>4H', 0xf800, 0x07e0, 0x001f, 0xffff) + b'\x1b'*512
                values = rect_packets(tx, 0xa5, geom, body, limit)
            else:
                raw = (b'\xf8\x00'*16 + b'\x00\x1f'*16)*64
                packed = compress(raw) if a.action == 'lz4' else None
                if packed is not None and 0 < len(packed) < len(raw):
                    values = rect_packets(tx, 0xa4, geom, packed, limit, bg=len(packed), crc_body=raw)
                else:
                    values = rect_packets(tx, 0xa3 if a.action == 'sink' else 0xa2, geom, raw, limit)
        await asyncio.wait_for(client.start_notify(uuid(3), on_status), 8)
        for v in values:
            await write(2 if a.action == 'tile' else 6, v, response=False)
            if done.done() and done.result() != 1:
                raise RuntimeError('Panel rejected a fragment')
        if await asyncio.wait_for(done, 8) != 1:
            raise RuntimeError('Panel rejected pixels')
        print('Verified completion notification:', f'tx={tx}, index=0x{expected_index:04X}')


def parse(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('address', help='BLE address returned by the scan')
    p.add_argument('action', nargs='?', default='info', choices=(
        'info', 'lights', 'clear', 'tile', 'mono', 'indexed4', 'raw', 'lz4', 'sink', 'boot-time', 'upload'))
    p.add_argument('--id', type=lambda s: bytes.fromhex(s.replace(':', '')), help='expected six-byte board ID')
    p.add_argument('--backlight', type=int, default=55)
    p.add_argument('--rgb', nargs=3, type=int, default=(100, 0, 30))
    p.add_argument('--ms', type=int, default=1500)
    p.add_argument('--image', type=Path)
    p.add_argument('--asset-value', type=int, default=20, help='confirmed Write Request value capacity, default 20')
    a = p.parse_args(argv)
    if (a.id is not None and len(a.id) != 6) or (a.action != 'info' and a.id is None):
        p.error('Specify the expected six-byte --id for all write actions')
    if not (0 <= a.ms <= 10000 and 20 <= a.asset_value <= 244 and
            all(0 <= v <= 100 for v in (a.backlight, *a.rgb))):
        p.error('Argument outside firmware limits')
    if a.action == 'upload' and a.image is None:
        p.error('upload requires --image')
    return a


if __name__ == '__main__':
    asyncio.run(run(parse()))
