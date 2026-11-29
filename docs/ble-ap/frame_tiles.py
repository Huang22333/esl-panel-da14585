# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Split landscape 320x240 big-endian RGB565 frames into native display tiles."""
from pathlib import Path

WIDTH, HEIGHT = 320, 240
FRAME_BYTES = WIDTH * HEIGHT * 2


def native_tiles(frame):
    if len(frame) != FRAME_BYTES:
        raise ValueError(f'Expected {FRAME_BYTES} RGB565 bytes, got {len(frame)}')
    for index in range(300):
        tx, ty = index % 15, index // 15
        # Native (nx, ny) corresponds to landscape (ny, 239 - nx).
        offsets = (((239 - tx * 16 - col) * WIDTH + ty * 16 + row) * 2
                   for row in range(16) for col in range(16))
        yield b''.join(frame[offset:offset + 2] for offset in offsets)


def changed_tiles(paths):
    """Yield changed tiles in file order. Caller must abort on any missing ACK."""
    previous = None
    for path in paths:
        with Path(path).open('rb') as f:
            frame = f.read(FRAME_BYTES + 1)
        try:
            current = tuple(native_tiles(frame))
        except ValueError as exc:
            raise ValueError(f'{path}: {exc}') from exc
        for index, pixels in enumerate(current):
            if previous is None or previous[index] != pixels:
                yield index, 'frame', pixels
        previous = current
