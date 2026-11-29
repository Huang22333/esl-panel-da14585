# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
import struct
import unittest

from mixed_dashboard import MODES, backdrop, packets, regions, dashboard_values


class MixedDashboardTests(unittest.TestCase):
    def test_backdrop_size(self):
        self.assertEqual(len(backdrop().big_endian()), 153600)

    def test_all_encodings_and_pixel_equivalence(self):
        for sample in range(30):
            for i, (mixed, raw, compress) in enumerate(regions(dashboard_values(sample))):
                values = tuple(packets(1, mixed, 247, compress))
                self.assertEqual(values[0][0], MODES[i])
                self.assertTrue(all(len(v) <= 244 for v in values))
                op, x, y, w, h, bg, fg, payload = mixed
                self.assertTrue(0 <= x < x+w <= 240 and 0 <= y < y+h <= 320)
                expect = struct.unpack(f'>{w*h}H', raw[-1])
                if op == 0xA5:
                    self.assertEqual(len(values), 1)
                    palette = struct.unpack('>4H', payload[:8])
                    actual = tuple(palette[(payload[8+j//4] >> (6-2*(j%4))) & 3] for j in range(w*h))
                elif op == 0xA0:
                    actual = tuple(fg if payload[j//8] & (128 >> j%8) else bg for j in range(w*h))
                else:
                    actual = struct.unpack(f'>{w*h}H', payload)
                self.assertEqual(actual, expect)
