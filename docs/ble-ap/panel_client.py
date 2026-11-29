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


async def upload_asset(client, characteristic, kind, payload, timeout, chunk_size):
    async def write(data):
        await asyncio.wait_for(client.write_gatt_char(characteristic, data, response=True), timeout)

    await write(struct.pack('<BBHI', 1, kind, len(payload), zlib.crc32(payload)))
    for sector in range(10 if kind == 1 else 1):
        await write(bytes((2, sector)))
    at = 0
    started = time.monotonic()
    while at < len(payload):
        size = min(chunk_size, 256 - (at % 256), len(payload) - at)
        await write(struct.pack('<BH', 3, at) + payload[at:at + size])
        at += size
    await write(b'\x04')
    print(f'Asset committed ({len(payload)} bytes in {time.monotonic()-started:.1f}s); applied at next boot')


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
            if args.image or args.boot_ms is not None:
                from pack_offline import validate
                control = service.get_characteristic(ASSET_UUID)
                if control is None:
                    raise SystemExit('Panel firmware does not permit asset provisioning')
                chunk = min(241, max(17, tile.max_write_without_response_size - 3)) if args.fast else 17
                uploads = []
                if args.image:
                    payload = args.image.read_bytes()
                    validate(payload)
                    uploads.append((1, payload))
                if args.boot_ms is not None:
                    fields = struct.pack('<H20s', args.boot_ms, args.title.encode('ascii').ljust(20, b' '))
                    uploads.append((2, fields))
                key = args.key
                if key is None:
                    await asyncio.wait_for(client.write_gatt_char(control, b'\x05', response=True), args.timeout)
                    code = (await asyncio.to_thread(getpass, 'Enter the 16 hex digits shown on the panel: ')).strip()
                    if not re.fullmatch(r'[0-9a-fA-F]{16}', code):
                        raise SystemExit('Expected exactly 16 hex digits')
                    key = int(code, 16)
                await asyncio.wait_for(client.write_gatt_char(control, b'\0' + struct.pack('<Q', key),
                                                              response=True), args.timeout)
                for kind, payload in uploads:
                    await upload_asset(client, control, kind, payload, args.timeout, chunk)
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


if __name__ == '__main__':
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
    cli.add_argument('--image', type=Path, help='upload a validated ELI1 asset')
    cli.add_argument('--boot-ms', type=int, metavar='MS', help='configure startup page duration (0–10000)')
    cli.add_argument('--title', default='ESL DISPLAY', help='startup page title')
    cli.add_argument('--key', metavar='HEX', help='legacy lab provisioning key; omit for on-screen code')
    cli.add_argument('--clear', action='store_true', help='fill the entire display black on the board')
    cli.add_argument('--backlight', type=percent, metavar='PCT', help='LCD backlight 0–100, without changing pixels')
    cli.add_argument('--rgb', type=percent, nargs=3, metavar=('R', 'G', 'B'), help='independent RGB LED levels 0–100')
    cli.add_argument('--lights', action='store_true', help='read back the requested light levels')
    args = cli.parse_args()
    args.controls = args.clear or args.backlight is not None or args.rgb is not None or args.lights
    if args.controls and not args.address:
        cli.error('display controls require --address')
    if args.controls and (args.chart or args.frame or args.image or args.boot_ms is not None):
        cli.error('use display controls separately from frame transfer or asset provisioning')
    if (args.chart or args.frame) and not args.address:
        cli.error('--chart and --frame require --address')
    if (args.chart or args.frame) and (args.image or args.boot_ms is not None):
        cli.error('send live frames and provision assets in separate invocations')
    if args.image or args.boot_ms is not None:
        if not args.address or not args.id or len(args.id) != 6:
            cli.error('provisioning requires --address and a six-byte --id')
        if args.key is not None:
            if not re.fullmatch(r'[0-9a-fA-F]{16}', args.key):
                cli.error('--key must be exactly 16 hex digits')
            args.key = int(args.key, 16)
        if args.boot_ms is not None and (not 0 <= args.boot_ms <= 10000 or len(args.title) > 20 or
                                        any(c not in '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ- ' for c in args.title)):
            cli.error('use 0–10000 ms and up to 20 uppercase letters, digits, spaces or hyphens')
    asyncio.run(run(args))
