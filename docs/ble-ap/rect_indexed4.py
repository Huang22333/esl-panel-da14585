# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Encode ESL A5 rectangles from RGB565 colors and native row-major indices."""
import struct

from frame_tiles import HEIGHT, WIDTH

# The physical LCD is portrait, unlike the landscape host frame dimensions.
NATIVE_WIDTH, NATIVE_HEIGHT = HEIGHT, WIDTH
RAW, INDEXED4 = 0xA2, 0xA5
MAX_PAYLOAD = 4096
MAX_VALUE_LENGTH = 244  # ATT MTU 247 minus the 3-byte Write Command overhead.
RECT_ACK_INDEX = 0xFFFF


def validate_region(x, y, width, height):
    if not (0 <= x < x + width <= NATIVE_WIDTH and 0 <= y < y + height <= NATIVE_HEIGHT):
        raise ValueError(f'Rectangle must fit the native {NATIVE_WIDTH}x{NATIVE_HEIGHT} LCD')


def indexed4_payload(width, height, palette, indices):
    """Return four RGB565 BE entries plus MSB-first indices, with zero tail bits.

    Indices are supplied unpacked (one integer 0..3 per pixel). Rows are
    continuous, with no byte alignment between rows; no rotation is applied.
    """
    validate_region(0, 0, width, height)
    pixels = width * height
    if len(indices) != pixels:
        raise ValueError(f'Expected {pixels} native-order palette indices')
    size = 8 + (pixels + 3) // 4
    if size > MAX_PAYLOAD:
        raise ValueError(f'Indexed4 payload exceeds {MAX_PAYLOAD} bytes')
    palette = tuple(palette)
    if len(palette) != 4 or any(not isinstance(c, int) or not 0 <= c <= 0xFFFF for c in palette):
        raise ValueError('Palette must contain exactly four RGB565 words (0..65535)')
    payload = bytearray(size)
    struct.pack_into('>4H', payload, 0, *palette)
    for pos, index in enumerate(indices):
        if not isinstance(index, int) or not 0 <= index <= 3:
            raise ValueError(f'Palette index at pixel {pos} must be an integer from 0 to 3')
        payload[8 + pos // 4] |= index << (6 - 2 * (pos % 4))
    return bytes(payload)


def rectangle_values(opcode, txid, x, y, width, height, payload, value_length, *, corrupt_crc=False):
    """Yield GATT values for an A2 raw or A5 indexed rectangle, not ATT packets."""
    from panel_image_demo import packets

    validate_region(x, y, width, height)
    if not 1 <= txid <= 0xFFFF:
        raise ValueError('Transaction ID must be 1..65535')
    if not 20 <= value_length <= MAX_VALUE_LENGTH:
        raise ValueError(f'GATT value length must be 20..{MAX_VALUE_LENGTH} bytes')
    pixels = width * height
    if opcode == RAW:
        expected = pixels * 2
    elif opcode == INDEXED4:
        expected = 8 + (pixels + 3) // 4
    else:
        raise ValueError('Expected A2 raw or A5 indexed4 opcode')
    if len(payload) != expected or expected > MAX_PAYLOAD:
        raise ValueError(f'Payload must match the {expected}-byte rectangle and fit {MAX_PAYLOAD} bytes')
    # The existing rectangle packetizer handles the common header, CRC and A1
    # offsets. Its input is ATT MTU, not the GATT value length Bleak exposes.
    values = packets(txid, (opcode, x, y, width, height, 0, 0, payload), value_length + 3)
    first = next(values)
    if corrupt_crc:
        first = first[:15] + bytes((first[15] ^ 1,)) + first[16:]
    yield first
    yield from values


def indexed4_capacity(value):
    """Decode the v1 rectangle feature response, requiring indexed4 support."""
    if len(value) != 4:
        raise ValueError('Expected a 4-byte rectangle feature value')
    version, flags, capacity = struct.unpack('<BBH', value)
    if version != 1 or not flags & 1:
        raise ValueError('Panel does not advertise v1 indexed4 rectangles')
    if not 8 < capacity <= MAX_PAYLOAD:
        raise ValueError(f'Invalid indexed4 wire-payload capacity {capacity}')
    return capacity


def checked_panel_status(value, board_id):
    """Return the status code, transaction ID and index for this panel or None."""
    if len(board_id) != 6 or len(value) != 12 or value[0] != 1 or value[2:8] != board_id:
        return None
    return (value[1], *struct.unpack_from('<HH', value, 8))
