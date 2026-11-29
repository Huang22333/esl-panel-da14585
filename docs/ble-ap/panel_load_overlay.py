# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Render a two-color CPU demo widget in native ST7789 bit order."""
from test_panel_lights_demo import FONT

GLYPHS = {**FONT, 'M': (17, 27, 21, 21, 17, 17, 17), '/': (1, 1, 2, 4, 8, 16, 16)}

X, Y, W, H = 212, 164, 104, 72
BG, FG = 0x0863, 0x67ff
HISTORY = 20
# Scripted load: idle, burst, partial recovery, sustained load, then idle.
LOADS = (12, 17, 14, 23, 29, 48, 73, 91, 85, 98, 75, 46, 33, 24, 19,
         38, 63, 81, 77, 87, 69, 53, 36, 27, 13, 10, 19, 28, 21, 15)


def load_region(value, history, size=(W, H), *, label='CPU', unit='%', origin=None, fg=FG):
    width, height = size
    x0, y0 = origin if origin is not None else (316 - width, 236 - height)
    if not (0 <= x0 <= 320 - width and 0 <= y0 <= 240 - height):
        raise ValueError('Widget lies outside the screen')
    if not (W <= width <= 316 and H <= height <= 236 and width * height <= 4096 * 8):
        raise ValueError('Widget size exceeds screen or mono rectangle buffer')
    mask = bytearray((width * height + 7) // 8)

    def fill(x, y, w, h):
        for xx in range(x * width // W, (x + w) * width // W):
            for yy in range(y * height // H, (y + h) * height // H):
                i = xx * height + height - 1 - yy
                mask[i // 8] |= 0x80 >> (i % 8)

    def text(s, x, y, scale):
        for ch in s:
            for r, bits in enumerate(GLYPHS[ch]):
                for c in range(5):
                    if bits & (16 >> c):
                        fill(x + c * scale, y + r * scale, scale, scale)
            x += 6 * scale

    fill(0, 0, W, 1)
    fill(0, H - 1, W, 1)
    fill(0, 0, 1, H)
    fill(W - 1, 0, 1, H)
    text(label, 8, 9, 2)
    text('SIM' if unit == '%' else unit, 8, 27, 1)
    text(f'{value:3d}' + ('%' if unit == '%' else ''), 49, 12, 2)
    fill(8, 39, 88, 1)
    fill(8, 65, 88, 1)
    samples = tuple(history)[-HISTORY:]
    for i, v in enumerate(samples, HISTORY - len(samples)):
        bar_height = (23 * v + 50) // 100
        fill(13 + 4 * i, 65 - bar_height, 3, bar_height)
    return 0xa0, 240 - y0 - height, x0, height, width, BG, fg, bytes(mask)


DASHBOARD = (
    ('CPU', '%', (4, 4), 0x67ff),
    ('GPU', '%', (212, 4), 0xfc9f),
    ('RAM', '%', (4, 164), 0x97ed),
    ('NET', 'MB/S', (212, 164), 0xff0c),
)


def dashboard_values(i):
    j = i % len(LOADS)
    return LOADS[j], LOADS[(j + 9) % len(LOADS)], 48 + (3 * j % 29), LOADS[(j + 18) % len(LOADS)]


def dashboard_regions(values, histories):
    return tuple(load_region(value, history, label=label, unit=unit, origin=origin, fg=fg)
                 for (label, unit, origin, fg), value, history in zip(DASHBOARD, values, histories, strict=True))
