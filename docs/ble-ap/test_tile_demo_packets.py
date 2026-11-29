# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Offline regression: python -B docs/ble-ap/test_tile_demo_packets.py."""

import binascii
import io
import struct
import unittest
from contextlib import redirect_stdout
from unittest.mock import patch

import tile_demo_packets


class DemoPacketTests(unittest.TestCase):
    def test_full_chart_tiles(self):
        tiles = list(tile_demo_packets.chart_tiles())
        self.assertEqual([i for i, _, _ in tiles], list(range(300)))
        self.assertTrue(all(len(payload) == 512 for _, _, payload in tiles))

        def pixel(x, y):
            native_x, native_y = 239 - y, x
            index = (native_y // 16) * 15 + native_x // 16
            offset = ((native_y % 16) * 16 + native_x % 16) * 2
            return struct.unpack_from('>H', tiles[index][2], offset)[0]

        self.assertEqual([pixel(x, 200) for x in (40, 120, 200, 280)],
                         [0xF800, 0x07E0, 0x001F, 0x07FF])
        self.assertEqual([pixel(x, 165) for x in (10, 310)], [0, 0xFFFF])
        self.assertEqual(pixel(0, 0), 0xFFFF)
        self.assertEqual(pixel(319, 239), 0xFFFF)

    def test_all_att_mtus(self):
        for mtu in range(23, 248):
            with self.subTest(mtu=mtu):
                output = io.StringIO()
                with patch('sys.argv', ['tile_demo_packets.py', '--mtu', str(mtu)]), redirect_stdout(output):
                    tile_demo_packets.main()
                lines = iter(output.getvalue().splitlines())
                fragment_bytes = mtu - 13
                for transfer_id, (index, label, color) in enumerate([
                    (14, 'top-left-green', 0x07E0),
                    (299, 'top-right-white', 0xFFFF),
                    (0, 'bottom-left-yellow', 0xFFE0),
                    (285, 'bottom-right-blue', 0x001F),
                ], 1):
                    self.assertEqual(next(lines), f'tile {index} {label}')
                    expected = struct.pack('>H', color) * 256
                    crc = binascii.crc_hqx(expected, 0xFFFF)
                    for offset in range(0, 512, fragment_bytes):
                        value = bytes.fromhex(next(lines))
                        self.assertLessEqual(len(value), mtu - 3)
                        self.assertEqual(struct.unpack('<BHHHHB', value[:10]),
                                         (0xA1, index, transfer_id, offset, crc, 0))
                        self.assertEqual(value[10:], expected[offset:offset + fragment_bytes])
                self.assertIsNone(next(lines, None))


if __name__ == '__main__':
    unittest.main()
