# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
import contextlib
import io
from pathlib import Path
import struct
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import AsyncMock, patch
import zlib

import panel_client as panel
from pack_offline import HEADER, MAGIC, PAYLOAD_SIZE


PANEL_ID = bytes.fromhex('123456789abc')
TARGET = ['--address', 'test-panel', '--id', PANEL_ID.hex()]
ELI1_PIXELS = bytes(PAYLOAD_SIZE)
ELI1 = HEADER.pack(MAGIC, 320, 240, zlib.crc32(ELI1_PIXELS)) + ELI1_PIXELS
RGB = bytes(range(256)) * 600


class FakePanel:
    def __init__(self, flags, mtu=23):
        self.flags = flags
        self.mtu = mtu
        self.chars = {
            panel.TILE_UUID: SimpleNamespace(properties=['write', 'write-without-response'],
                                             max_write_without_response_size=mtu - 3),
            panel.STATUS_UUID: SimpleNamespace(properties=['read']),
            panel.ASSET_UUID: SimpleNamespace(properties=['write']),
        }
        if flags is not None:
            self.chars[panel.READBACK_UUID] = SimpleNamespace(properties=['read'])
        self.service = SimpleNamespace(get_characteristic=self.chars.get)
        self.services = SimpleNamespace(get_service={panel.SERVICE_UUID: self.service}.get)
        self.assets = {2: struct.pack('<H20s', 500, b'DEFAULT'), 4: b'ESL-Panel'}
        self.commands = []
        self.selection = None
        self.requests = 0
        self.authenticated = False
        self.bad_crc = False
        self.upload = None

    async def __aenter__(self):
        self.selection = None
        self.authenticated = False
        return self

    async def __aexit__(self, *_):
        pass

    async def write_gatt_char(self, characteristic, data, *, response):
        assert response and characteristic is self.chars[panel.ASSET_UUID]
        assert len(data) <= self.mtu - 3
        self.commands.append(bytes(data))
        opcode = data[0]
        if opcode == 5:
            assert data == b'\x05'
            self.requests += 1
            return
        if opcode == 0:
            self.authenticated = True
            return
        assert self.authenticated
        if opcode == 6:
            self.assets[4] = data[1:]
        elif opcode == 0x21:
            assert len(data) == 2
            self.selection = (data[1], None, None)
        elif opcode == 0x20:
            _, kind, offset, count = struct.unpack('<BBIB', data)
            assert 0 < count <= 244 and offset < len(self.assets[kind])
            self.selection = (kind, offset, count)
        elif opcode in (1, 0x10):
            if opcode == 1:
                _, kind, length, crc = struct.unpack('<BBHI', data)
            else:
                _, length, crc = struct.unpack('<BII', data)
                kind = 1
            self.upload = (kind, length, crc, bytearray())
        elif opcode in (3, 0x12):
            fmt = '<BH' if opcode == 3 else '<BI'
            _, offset = struct.unpack_from(fmt, data)
            payload = self.upload[3]
            assert offset == len(payload)
            payload.extend(data[struct.calcsize(fmt):])
        elif opcode in (4, 0x13):
            kind, length, crc, payload = self.upload
            assert len(payload) == length and zlib.crc32(payload) == crc
            self.assets[kind] = bytes(payload)
        else:
            assert opcode in (2, 0x11)

    async def read_gatt_char(self, characteristic, *, use_cached):
        assert not use_cached
        if characteristic is self.chars[panel.STATUS_UUID]:
            return b'\x01\x00' + PANEL_ID + bytes(4)
        assert characteristic is self.chars[panel.READBACK_UUID]
        if self.selection is None:
            return bytes((1, self.flags))
        assert self.authenticated
        kind, offset, count = self.selection
        data = self.assets.get(kind, b'')
        if offset is None:
            return struct.pack('<II', len(data), zlib.crc32(data) ^ self.bad_crc)
        return data[offset:offset + min(count, self.mtu - 2)]


class PanelAssetTests(unittest.IsolatedAsyncioTestCase):
    async def cli(self, fake, *argv, code='0012'):
        bleak = SimpleNamespace(BleakClient=lambda *_args, **_kw: fake)
        found = {'test-panel': (object(), 'ESL-Panel')}
        with (patch.dict(sys.modules, {'bleak': bleak}),
              patch.object(panel, 'main', AsyncMock(return_value=found)),
              patch.object(panel, 'getpass', return_value=code),
              contextlib.redirect_stdout(io.StringIO()) as stdout):
            await panel.run(panel.parse_args([*TARGET, *argv]))
        return stdout.getvalue()

    async def test_combined_rgb_write_read_and_second_authentication(self):
        fake = FakePanel(flags=1, mtu=247)
        with tempfile.TemporaryDirectory() as tmp:
            offline, splash, read_image, read_splash = (Path(tmp, name) for name in ('in.raw', 'in.eli1', 'out.raw', 'out.eli1'))
            offline.write_bytes(RGB)
            splash.write_bytes(ELI1)
            output = await self.cli(fake, '--fast', '--image', str(offline), '--splash', str(splash),
                                    '--boot-ms', '1234', '--name', 'Test Panel', '--read-settings',
                                    '--read-image', str(read_image), '--read-splash', str(read_splash))
            self.assertEqual(read_image.read_bytes(), RGB)
            self.assertEqual(read_splash.read_bytes(), ELI1)
            self.assertIn('boot_ms: 1234', output)
            self.assertIn('Advertising name: Test Panel', output)
            await self.cli(fake, '--read-settings', code='0009')
        self.assertEqual(fake.requests, 2)
        self.assertEqual([cmd for cmd in fake.commands if cmd[0] == 0], [b'\0\x0c\0', b'\0\x09\0'])
        self.assertEqual([cmd[1] for cmd in fake.commands if cmd[0] == 0x11], list(range(38)))
        self.assertEqual([cmd[1] for cmd in fake.commands if cmd[0] == 2], [*range(10), 0])
        self.assertEqual([cmd[1] for cmd in fake.commands if cmd[0] == 1], [3, 2])

    async def test_default_mtu_advances_by_actual_read_length(self):
        fake = FakePanel(flags=0)
        await self.cli(fake, '--read-settings', code='00000000000000fF')
        self.assertEqual(fake.commands[:2], [b'\x05', b'\0\xff' + bytes(7)])
        self.assertIn(struct.pack('<BBIB', 0x20, 2, 0, 22), fake.commands)
        self.assertIn(struct.pack('<BBIB', 0x20, 2, 21, 1), fake.commands)

    async def test_crc_and_absent_image_leave_destination_intact(self):
        fake = FakePanel(flags=1)
        with tempfile.TemporaryDirectory() as tmp:
            destination = Path(tmp, 'splash.eli1')
            destination.write_bytes(b'original')
            output = await self.cli(fake, '--read-splash', str(destination))
            self.assertIn('Startup image: absent', output)
            self.assertEqual(destination.read_bytes(), b'original')
            self.assertFalse(any(cmd[0] == 0x20 for cmd in fake.commands))
            fake.assets[3] = ELI1
            fake.bad_crc = True
            fake.mtu = 247
            with self.assertRaisesRegex(SystemExit, 'CRC32 mismatch'):
                await self.cli(fake, '--read-splash', str(destination))
            self.assertEqual(destination.read_bytes(), b'original')

    async def test_old_firmware_keeps_hex_auth_or_explicit_rgb(self):
        fake = FakePanel(flags=None)
        await self.cli(fake, '--boot-ms', '0', code='0000000000000012')
        self.assertEqual(fake.commands[:2], [b'\x05', b'\0\x12' + bytes(7)])
        self.assertEqual([len(cmd) for cmd in fake.commands if cmd[0] == 3], [20, 8])
        await self.cli(fake, '--legacy-rgb', '--boot-ms', '1', code='0012')
        self.assertIn(b'\0\x0c\0', fake.commands)
        with self.assertRaisesRegex(SystemExit, 'requires panel firmware'):
            await self.cli(fake, '--read-settings')
        self.assertEqual(fake.requests, 2)

    async def test_non_rgb_rejects_splash_and_forced_rgb_code(self):
        fake = FakePanel(flags=0)
        with self.assertRaisesRegex(SystemExit, 'does not support'):
            await self.cli(fake, '--read-splash', 'out.eli1')
        self.assertEqual(fake.commands, [])
        with self.assertRaisesRegex(SystemExit, '16 hex digits'):
            await self.cli(fake, '--legacy-rgb', '--read-settings')
        self.assertEqual(fake.commands, [b'\x05'])

    def test_name_must_be_printable_ascii_with_no_edge_spaces(self):
        for invalid in ('', '  ', ' Test Panel', 'Test Panel ', 'x' * 20, 'name\n', '中文'):
            with self.subTest(invalid=invalid), contextlib.redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit):
                    panel.parse_args([*TARGET, '--name', invalid])
        self.assertEqual(panel.parse_args([*TARGET, '--name', 'Test Panel']).name, 'Test Panel')
