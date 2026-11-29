# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Offline wire-format and benchmark invariants; no Bleak or hardware needed."""
from contextlib import redirect_stdout
from io import StringIO
import struct
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import patch
import zlib

from bench_indexed4 import PALETTE, RECT_UUID, SERVICE_UUID, STATUS_UUID, mode_order, parse_args, run, sample_payloads
from rect_indexed4 import (INDEXED4, RAW, checked_panel_status, indexed4_capacity,
                           indexed4_payload, rectangle_values)


class Indexed4Test(unittest.TestCase):
    def test_known_bytes_continue_across_odd_width_rows(self):
        palette = (0x1234, 0x5678, 0x9ABC, 0xDEF0)
        # 3x3 rows [0,1,2], [3,2,1], [0,3,2]; bytes group every four
        # pixels continuously, including across the row boundaries.
        payload = indexed4_payload(3, 3, palette, bytes((0, 1, 2, 3, 2, 1, 0, 3, 2)))
        self.assertEqual(payload, bytes.fromhex('12 34 56 78 9A BC DE F0 1B 93 80'))

    def test_max_payload(self):
        width, height = 224, 73  # 16352 pixels -> exactly 4096 wire bytes.
        payload = indexed4_payload(width, height, PALETTE, bytes(width * height))
        self.assertEqual(len(payload), 4096)
        self.assertTrue(list(rectangle_values(INDEXED4, 1, 0, 0, width, height, payload, 244)))
        with self.assertRaises(ValueError):
            indexed4_payload(71, 231, PALETTE, bytes(71 * 231))  # 16353 pixels.

    def test_invalid_pixels_and_palette(self):
        for size, palette, indices in (
            ((0, 1), PALETTE, []), ((2, 2), PALETTE, [0]), ((1, 1), PALETTE, [4]),
            ((1, 1), PALETTE, [-1]), ((1, 1), PALETTE, [1.5]),
            ((1, 1), (0, 1, 2), [0]), ((1, 1), (-1, 1, 2, 3), [0]),
            ((1, 1), (0, 1, 2, 0x10000), [0]),
        ):
            with self.subTest(size=size, palette=palette, indices=indices), self.assertRaises(ValueError):
                indexed4_payload(*size, palette, indices)

    def test_packet_header_offsets_crc_and_value_limits(self):
        payload = indexed4_payload(5, 27, PALETTE, bytes(i % 4 for i in range(135)))
        for limit in (20, 31, 244):
            with self.subTest(limit=limit):
                first, *continuations = rectangle_values(INDEXED4, 0x4321, 23, 100, 5, 27, payload, limit)
                self.assertEqual(struct.unpack('<B7HI', first[:19]),
                                 (0xA5, 0x4321, 23, 100, 5, 27, 0, 0, zlib.crc32(payload)))
                self.assertGreater(len(first), 19)
                self.assertLessEqual(len(first), limit)
                assembled = bytearray(first[19:])
                for value in continuations:
                    self.assertGreater(len(value), 5)
                    self.assertLessEqual(len(value), limit)
                    self.assertEqual(struct.unpack('<BHH', value[:5]), (0xA1, 0x4321, len(assembled)))
                    assembled.extend(value[5:])
                self.assertEqual(assembled, payload)

    def test_corrupt_crc_changes_only_crc_field(self):
        payload = indexed4_payload(5, 27, PALETTE, bytes(135))
        args = (INDEXED4, 42, 0, 0, 5, 27, payload, 20)
        good = list(rectangle_values(*args))
        bad = list(rectangle_values(*args, corrupt_crc=True))
        self.assertEqual(bad[0][:15], good[0][:15])
        self.assertEqual(bad[0][15], good[0][15] ^ 1)
        self.assertEqual(bad[0][16:], good[0][16:])
        self.assertEqual(bad[1:], good[1:])

    def test_invalid_packet_arguments(self):
        payload = bytes(9)
        for args in (
            (2, 1, 0, 0, 1, 1, payload, 20), (INDEXED4, 0, 0, 0, 1, 1, payload, 20),
            (INDEXED4, 1, 239, 319, 2, 1, payload, 20), (INDEXED4, 1, 0, 0, 1, 1, payload, 19),
            (INDEXED4, 1, 0, 0, 1, 1, payload, 245), (INDEXED4, 1, 0, 0, 1, 1, payload[:-1], 20),
            (RAW, 1, 0, 0, 65, 32, bytes(65 * 32 * 2), 244),
        ):
            with self.subTest(args=args[:6]), self.assertRaises(ValueError):
                list(rectangle_values(*args))

    def test_discovery_and_status(self):
        self.assertEqual(indexed4_capacity(b'\x01\x01\x00\x10'), 4096)
        self.assertEqual(indexed4_capacity(b'\x01\x81\x01\x02'), 513)
        for value in (b'', b'\x01\x01\x00', b'\x02\x01\x00\x10', b'\x01\x00\x00\x10',
                      b'\x01\x01\x08\x00', b'\x01\x01\x01\x10'):
            with self.subTest(value=value), self.assertRaises(ValueError):
                indexed4_capacity(value)
        board_id = bytes.fromhex('01 23 45 67 89 AB')
        ack = b'\x01\x02' + board_id + b'\x21\x43\xff\xff'
        self.assertEqual(checked_panel_status(ack, board_id), (2, 0x4321, 0xFFFF))
        self.assertIsNone(checked_panel_status(ack + b'\0', board_id))
        self.assertIsNone(checked_panel_status(b'\x02' + ack[1:], board_id))
        self.assertIsNone(checked_panel_status(ack[:-1], board_id))
        self.assertIsNone(checked_panel_status(ack, board_id[::-1]))
        self.assertIsNone(checked_panel_status(ack, board_id[:-1]))

    def test_default_benchmark_pattern_and_pair_order(self):
        args = parse_args(['--address', 'example', '--id', '01:23:45:67:89:AB'])
        width, height = args.size
        self.assertEqual((width, height), (64, 32))
        self.assertEqual([mode_order(i) for i in range(4)], [(RAW, INDEXED4), (INDEXED4, RAW)] * 2)
        previous_raw = None
        for sample in range(4):
            raw, indexed = (sample_payloads(width, height, sample)[op] for op in (RAW, INDEXED4))
            self.assertNotEqual(raw, previous_raw)
            previous_raw = raw
            palette = [indexed[i:i + 2] for i in (0, 2, 4, 6)]
            decoded = b''.join(palette[(value >> shift) & 3] for value in indexed[8:] for shift in (6, 4, 2, 0))
            self.assertEqual(raw, decoded)
            self.assertEqual(len(set(palette)), 4)
            for opcode, payload, size, count, wire in ((RAW, raw, 4096, 18, 4200),
                                                       (INDEXED4, indexed, 520, 3, 549)):
                values = list(rectangle_values(opcode, 1, 0, 0, width, height, payload, 244))
                self.assertEqual(len(payload), size)
                self.assertEqual(len(values), count)
                self.assertEqual(sum(map(len, values)), wire)


class BenchmarkTest(unittest.IsolatedAsyncioTestCase):
    async def exercise(self, *, identity=None, features=b'\x01\x01\x00\x10', error=None):
        args = parse_args(['--address', 'example', '--id', '01:23:45:67:89:AB',
                           '--count', '2', '--hold', '0', '--corrupt-crc'])
        panel = args.id if identity is None else identity
        status = SimpleNamespace(properties=['read', 'notify'])
        rect = SimpleNamespace(properties=['read', 'write-without-response'], max_write_without_response_size=244)
        characteristic = {STATUS_UUID: status, RECT_UUID: rect}.get
        service = SimpleNamespace(get_characteristic=characteristic)
        transactions = []
        connections = []

        class Client:
            services = SimpleNamespace(get_service={SERVICE_UUID: service}.get)

            def __init__(self, device, **kwargs):
                connections.append(device.address)

            async def __aenter__(self):
                return self

            async def __aexit__(self, *_):
                return False

            async def read_gatt_char(self, char, *, use_cached):
                if char is status:
                    return b'\x01\x01' + panel + b'\x01\x00\xff\xff'
                return features

            async def start_notify(self, char, callback):
                self.notify = callback

            async def write_gatt_char(self, char, value, *, response):
                if value[0] != 0xA1:
                    op, txid, x, y, width, height, bg, fg, crc = struct.unpack('<B7HI', value[:19])
                    transactions.append((op, txid))
                    self.expected_len = width * height * 2 if op == RAW else 8 + (width * height + 3) // 4
                    self.payload, self.txid, self.crc = bytearray(value[19:]), txid, crc
                    # A matching TX alone must not admit non-rectangle ACKs.
                    self.notify(status, b'\x01\x02' + panel + struct.pack('<HH', txid, 0))
                else:
                    self.payload.extend(value[5:])
                if len(self.payload) == self.expected_len:
                    code = 1 if zlib.crc32(self.payload) == self.crc else 2
                    self.notify(status, bytes((1, code)) + panel + struct.pack('<HH', self.txid, 0xFFFF))

        async def scan(predicate, **kwargs):
            device = SimpleNamespace(address='EXAMPLE')
            return device if predicate(device, None) else None

        bleak = SimpleNamespace(BleakClient=Client, BleakScanner=SimpleNamespace(find_device_by_filter=scan))
        output = StringIO()
        with patch.dict(sys.modules, {'bleak': bleak}), patch('bench_indexed4.sys.platform', 'offline'), redirect_stdout(output):
            if error is None:
                await run(args)
            else:
                with self.assertRaisesRegex(*error):
                    await run(args)
        self.assertEqual(connections, ['EXAMPLE'])
        return transactions, output.getvalue()

    async def test_interleaved_transfers_on_one_fake_connection(self):
        transactions, output = await self.exercise()
        self.assertEqual(transactions, list(zip((INDEXED4, RAW, INDEXED4, INDEXED4, RAW), range(2, 7))))
        self.assertIn('CRC rejected (ACK 2)', output)
        self.assertIn('36 fragments, 8400 GATT value bytes total', output)
        self.assertIn('6 fragments, 1098 GATT value bytes total', output)

    async def test_fail_closed_before_pixels(self):
        for kwargs in (
            dict(identity=b'\0' * 6, error=(RuntimeError, 'identity mismatch')),
            dict(features=b'\x01\x00\x00\x10', error=(ValueError, 'does not advertise')),
            dict(features=b'\x01\x01\x07\x02', error=(RuntimeError, 'advertises 519')),
        ):
            with self.subTest(kwargs=kwargs):
                transactions, _ = await self.exercise(**kwargs)
                self.assertEqual(transactions, [])


if __name__ == '__main__':
    unittest.main()
