#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""BLE Central client for the DA14585副屏 / ESL-Panel."""
import argparse
import asyncio
from getpass import getpass
import re
import struct
import sys
import time
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'fwB'))
from tile_packets import SERVICE_UUID, TILE_UUID

STATUS_UUID = '8d31a865-ea91-456f-92a3-97e2db490003'
CONTROL_UUID = '8d31a865-ea91-456f-92a3-97e2db490005'
ASSET_UUID = '8d31a865-ea91-456f-92a3-97e2db490004'
READBACK_UUID = '8d31a865-ea91-456f-92a3-97e2db490007'
RGB565_BYTES = 320 * 240 * 2
READ_CHUNK_MAX = 244
SETTINGS = struct.Struct('<H20s')


async def upload_asset(write, kind, payload, write_size, *, rgb=False):
    started = time.monotonic()
    if rgb:
        await write(struct.pack('<BII', 0x10, len(payload), zlib.crc32(payload)))
        erase, data, commit, sectors = 0x11, 0x12, 0x13, 38
        header = struct.Struct('<BI')
    else:
        await write(struct.pack('<BBHI', 0x01, kind, len(payload), zlib.crc32(payload)))
        erase, data, commit = 0x02, 0x03, 0x04
        sectors = 1 if kind == 2 else 10
        header = struct.Struct('<BH')
    for sector in range(sectors):
        await write(bytes((erase, sector)))
    at = 0
    while at < len(payload):
        size = min(write_size - header.size, 256 - (at % 256), len(payload) - at)
        await write(header.pack(data, at) + payload[at:at + size])
        at += size
    await write(bytes((commit,)))
    print(f'Asset {kind} committed ({len(payload)} bytes in {time.monotonic()-started:.1f}s); applied at next boot')


async def read_asset(write, read, kind, lengths):
    await write(bytes((0x21, kind)))
    metadata = await read()
    if len(metadata) != 8:
        raise SystemExit(f'Invalid metadata for asset {kind}')
    length, crc = struct.unpack('<II', metadata)
    if length == 0 and crc == 0 and kind in (1, 3):
        return None
    if length not in lengths:
        raise SystemExit(f'Unexpected length {length} for asset {kind}')

    payload = bytearray()
    while len(payload) < length:
        count = min(READ_CHUNK_MAX, length - len(payload))
        await write(struct.pack('<BBIB', 0x20, kind, len(payload), count))
        block = await read()
        # The panel also caps each reply to its negotiated ATT MTU minus two.
        if not 1 <= len(block) <= count:
            raise SystemExit(f'Invalid chunk at offset {len(payload)} for asset {kind}')
        payload.extend(block)
    if zlib.crc32(payload) != crc:
        raise SystemExit(f'CRC32 mismatch for asset {kind}')
    return bytes(payload)


async def authenticate_asset(write, rgb, key):
    if key is not None:
        if rgb:
            raise SystemExit('RGB panels require a fresh four-digit screen code; omit --key')
        await write(struct.pack('<BQ', 0, int(key, 16)))
        return

    await write(b'\x05')
    if rgb:
        pattern, label, fmt, base = r'[0-9]{4}', '4 decimal digits', '<BH', 10
    else:
        pattern, label, fmt, base = r'[0-9a-fA-F]{16}', '16 hex digits', '<BQ', 16
    code = (await asyncio.to_thread(getpass, f'Enter the {label} shown on the panel: ')).strip()
    if not re.fullmatch(pattern, code):
        raise SystemExit(f'Expected exactly {label}')
    await write(struct.pack(fmt, 0, int(code, base)))


async def provision_assets(client, service, tile, args):
    from pack_offline import HEADER, PAYLOAD_SIZE, validate

    asset = service.get_characteristic(ASSET_UUID)
    if asset is None or 'write' not in asset.properties:
        raise SystemExit('Panel firmware does not permit asset provisioning')
    readback = service.get_characteristic(READBACK_UUID)
    needs_readback = args.read_image or args.read_splash or args.read_settings
    if readback is None and (needs_readback or args.splash or args.name is not None):
        raise SystemExit('This operation requires panel firmware with the asset readback characteristic (0007)')

    async def write(data):
        await asyncio.wait_for(client.write_gatt_char(asset, data, response=True), args.timeout)

    async def read():
        return bytes(await asyncio.wait_for(client.read_gatt_char(readback, use_cached=False), args.timeout))

    rgb = args.legacy_rgb
    if readback is not None:
        capability = await read()
        if len(capability) != 2 or capability[0] != 1 or capability[1] & ~1:
            raise SystemExit('Unexpected asset capability format')
        rgb = bool(capability[1] & 1)
    if (args.splash or args.read_splash) and not rgb:
        raise SystemExit('This panel does not support an ELI1 startup image')

    uploads = []
    if args.image:
        payload = args.image.read_bytes()
        if rgb:
            if len(payload) != RGB565_BYTES:
                raise SystemExit(f'Offline RGB565 image must contain {RGB565_BYTES} raw big-endian bytes')
        else:
            validate(payload)
        uploads.append((1, payload))
    if args.splash:
        payload = args.splash.read_bytes()
        validate(payload)
        uploads.append((3, payload))
    if args.boot_ms is not None:
        uploads.append((2, SETTINGS.pack(args.boot_ms, args.title.encode('ascii').ljust(20, b' '))))

    await authenticate_asset(write, rgb, args.key)
    write_size = 20
    if args.fast and 'write-without-response' in tile.properties:
        write_size = min(244, max(write_size, tile.max_write_without_response_size))
    for kind, payload in uploads:
        await upload_asset(write, kind, payload, write_size, rgb=(kind == 1 and rgb))
    if args.name is not None:
        await write(b'\x06' + args.name.encode('ascii'))
        print('Advertising name saved; applied the next time advertising starts')

    eli1_length = HEADER.size + PAYLOAD_SIZE
    for kind, destination, length, label in (
        (1, args.read_image, RGB565_BYTES if rgb else eli1_length, 'Offline image'),
        (3, args.read_splash, eli1_length, 'Startup image'),
    ):
        if destination is not None:
            payload = await read_asset(write, read, kind, (length,))
            if payload is None:
                print(f'{label}: absent')
            else:
                destination.write_bytes(payload)
                print(f'{label}: saved {len(payload)} bytes to {destination}')
    if args.read_settings:
        fields = await read_asset(write, read, 2, (SETTINGS.size,))
        boot_ms, _ = SETTINGS.unpack(fields)
        name = await read_asset(write, read, 4, range(1, 20))
        if not all(0x20 <= byte <= 0x7e for byte in name) or not name.strip():
            raise SystemExit('Invalid advertising name in asset readback')
        print(f'boot_ms: {boot_ms}')
        print(f'Advertising name: {name.decode("ascii")}')


async def main(args):
    from bleak import BleakScanner

    found = {}
    async with BleakScanner(service_uuids=[SERVICE_UUID]) as scanner:
        async for device, adv in scanner.advertisement_data():
            if SERVICE_UUID.lower() not in {u.lower() for u in adv.service_uuids}:
                continue
            found[device.address.casefold()] = (device, adv.local_name)
            if args.address and device.address.casefold() == args.address.casefold():
                break
    return found


async def run(args):
    if args.address:
        try:
            found = await asyncio.wait_for(main(args), args.timeout)
        except TimeoutError:
            raise SystemExit('Selected screen not seen in its service advertisements')
        device, _ = found[args.address.casefold()]
        from bleak import BleakClient
        async with BleakClient(device, timeout=args.timeout) as client:
            service = client.services.get_service(SERVICE_UUID)
            if service is None:
                raise SystemExit('Expected service is missing')
            tile = service.get_characteristic(TILE_UUID)
            if tile is None or 'write' not in tile.properties:
                raise SystemExit('Expected writable tile characteristic is missing')
            status = service.get_characteristic(STATUS_UUID)
            if status is None:
                raise SystemExit('Expected status characteristic is missing')
            info = bytes(await asyncio.wait_for(client.read_gatt_char(status, use_cached=False), args.timeout))
            if len(info) != 12 or info[0] != 1:
                raise SystemExit('Unexpected panel status format')
            print(f'Panel ID: {info[2:8].hex(":").upper()}')
            if args.id and info[2:8] != args.id:
                raise SystemExit('Panel identity does not match; no pixels sent')
            if args.controls:
                control = service.get_characteristic(CONTROL_UUID)
                if control is None:
                    raise SystemExit('Panel lacks display controls; install the controls firmware')
                commands = []
                if args.clear:
                    commands.append(('Screen cleared', b'\x01'))
                if args.backlight is not None:
                    commands.append(('Backlight set', bytes((2, args.backlight))))
                if args.rgb is not None:
                    commands.append(('RGB set', bytes((3, *args.rgb))))
                for label, data in commands:
                    started = time.monotonic()
                    await asyncio.wait_for(client.write_gatt_char(control, data, response=True), args.timeout)
                    print(f'{label} ({(time.monotonic()-started)*1000:.0f} ms)')
                state = bytes(await asyncio.wait_for(client.read_gatt_char(control, use_cached=False), args.timeout))
                if len(state) != 5 or state[0] != 1 or any(v > 100 for v in state[1:]):
                    raise SystemExit('Unexpected control state format')
                print(f'Backlight: {state[1]}%; RGB: {state[2]}, {state[3]}, {state[4]}%')
                return
            if args.assets:
                await provision_assets(client, service, tile, args)
                return
            if args.fast and 'write-without-response' not in tile.properties:
                raise SystemExit('Panel does not expose write without response')
            # Bleak reports the usable command payload, not the ATT MTU.
            mtu = min(247, tile.max_write_without_response_size + 3) if args.fast else 23
            # At small MTUs a single tile takes dozens of fragments. Fall back
            # to acknowledged writes rather than enqueue that many commands.
            command_mode = args.fast and mtu >= 141
            print(f'ATT encoder MTU {mtu}, write commands: {command_mode}')
            use_notify = args.fast and not args.read_ack and 'notify' in status.properties
            from panel_stream import TileStream
            stream = TileStream(info[2:8])
            if use_notify:
                await asyncio.wait_for(client.start_notify(status, stream.on_ack), args.timeout)
            print('ACK: sliding notification window' if use_notify else 'ACK: readback')
            from tile_demo_packets import CORNERS, chart_tiles
            if args.frame:
                from frame_tiles import changed_tiles
                payloads = changed_tiles(args.frame)
            else:
                payloads = (chart_tiles() if args.chart else
                            ((index, name, struct.pack('>H', color) * 256) for index, name, color in CORNERS))
            window = args.window if use_notify and command_mode else 1
            print(f'Tile window: {window}')

            async def send_fragment(data):
                await asyncio.wait_for(client.write_gatt_char(tile, data, response=not command_mode), args.timeout)

            async def read_status():
                return await asyncio.wait_for(client.read_gatt_char(status, use_cached=False), args.timeout)

            def progress(total, index):
                if (not args.chart and not args.frame) or total % 50 == 0:
                    print(f'tile {index} confirmed written', flush=True)

            started = time.monotonic()
            stats = await stream.send(payloads, send_fragment, read_status, mtu=mtu, window=window,
                                      notify=use_notify, timeout=args.timeout, progress=progress)
            print(f'{stats.tiles} tiles, {stats.fragments} fragments, {time.monotonic()-started:.2f}s '
                  f'(write API {stats.write_seconds:.2f}s; credit wait/drain {stats.credit_wait:.2f}s; '
                  f'fallback reads {stats.fallback_reads})')
    else:
        from bleak import BleakScanner
        devices = await BleakScanner.discover(timeout=args.timeout, return_adv=True,
                                              service_uuids=[SERVICE_UUID])
        for device, adv in devices.values():
            if SERVICE_UUID.lower() in {u.lower() for u in adv.service_uuids}:
                print(f'{device.address}  {adv.local_name or device.name or "(unnamed)"}')


def percent(value):
    v = int(value)
    if not 0 <= v <= 100:
        raise argparse.ArgumentTypeError('brightness must be between 0 and 100')
    return v


def parse_args(argv=None):
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--address', help='explicit target ID from scan; omit to list screens')
    cli.add_argument('--id', type=lambda value: bytes.fromhex(value.replace(':', '')),
                     help='expected six-byte panel ID; mismatches prevent writing')
    cli.add_argument('--fast', action='store_true', help='pipeline write commands with tile acknowledgments')
    cli.add_argument('--window', type=int, choices=range(1, 33), default=8, metavar="1..32",
                     help='in-flight tiles with write commands and notification ACKs')
    cli.add_argument('--read-ack', action='store_true', help='force synchronous readback for comparison')
    frames = cli.add_mutually_exclusive_group()
    frames.add_argument('--chart', action='store_true', help='send and verify a full 320x240 diagnostic chart')
    frames.add_argument('--frame', type=Path, nargs='+', metavar='RGB565',
                        help='send first landscape big-endian RGB565 frame, then only changed tiles')
    cli.add_argument('--timeout', type=int, choices=range(1, 61), default=10, metavar='SECONDS')
    cli.add_argument('--image', type=Path, help='upload offline image: raw big-endian RGB565 or ELI1, per capability')
    cli.add_argument('--read-image', type=Path, metavar='FILE', help='save the offline image in its native format')
    cli.add_argument('--splash', type=Path, metavar='ELI1', help='upload the startup image (RGB firmware only)')
    cli.add_argument('--read-splash', type=Path, metavar='FILE', help='save the startup image as ELI1')
    cli.add_argument('--read-settings', action='store_true', help='show startup duration and advertising name')
    cli.add_argument('--name', help='set advertising name (1–19 printable ASCII characters)')
    cli.add_argument('--legacy-rgb', action='store_true', help='use RGB565 and four-digit auth on old firmware without 0007')
    cli.add_argument('--boot-ms', type=int, metavar='MS', help='configure startup page duration (0–10000)')
    cli.add_argument('--title', default='ESL DISPLAY', help='startup page title')
    cli.add_argument('--key', metavar='HEX', help='legacy lab provisioning key; omit for on-screen code')
    cli.add_argument('--clear', action='store_true', help='fill the entire display black on the board')
    cli.add_argument('--backlight', type=percent, metavar='PCT', help='LCD backlight 0–100, without changing pixels')
    cli.add_argument('--rgb', type=percent, nargs=3, metavar=('R', 'G', 'B'), help='independent RGB LED levels 0–100')
    cli.add_argument('--lights', action='store_true', help='read back the requested light levels')
    args = cli.parse_args(argv)
    args.assets = any((args.image, args.splash, args.read_image, args.read_splash, args.read_settings,
                       args.boot_ms is not None, args.name is not None))
    args.controls = args.clear or args.backlight is not None or args.rgb is not None or args.lights
    if args.controls and not args.address:
        cli.error('display controls require --address')
    if args.controls and (args.chart or args.frame or args.assets):
        cli.error('use display controls separately from frame transfer or asset provisioning')
    if (args.chart or args.frame) and not args.address:
        cli.error('--chart and --frame require --address')
    if (args.chart or args.frame) and args.assets:
        cli.error('send live frames and provision assets in separate invocations')
    if args.assets:
        if not args.address or not args.id or len(args.id) != 6:
            cli.error('asset operations require --address and a six-byte --id')
        if args.key is not None and not re.fullmatch(r'[0-9a-fA-F]{16}', args.key):
            cli.error('--key must be exactly 16 hex digits')
        if args.name is not None and (not re.fullmatch(r'[ -~]{1,19}', args.name) or args.name != args.name.strip()):
            cli.error('--name must be 1–19 printable ASCII characters with no leading or trailing space')
        if args.boot_ms is not None and (not 0 <= args.boot_ms <= 10000 or len(args.title) > 20 or
                                        any(c not in '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ- ' for c in args.title)):
            cli.error('use 0–10000 ms and up to 20 uppercase letters, digits, spaces or hyphens')
        if args.read_image and args.read_splash and args.read_image.resolve() == args.read_splash.resolve():
            cli.error('--read-image and --read-splash require different output files')
    return args


if __name__ == '__main__':
    asyncio.run(run(parse_args()))
