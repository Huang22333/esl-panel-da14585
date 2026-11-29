# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Small dependency-free encoder for the raw LZ4 block format."""


def compress(data):
    out = bytearray()
    seen = {}
    anchor = pos = 0
    end = len(data)

    def ext(n):
        while n >= 255:
            out.append(255)
            n -= 255
        out.append(n)

    # Standard LZ4 block tail: last match starts >=12 bytes before end;
    # leave at least five trailing literals.
    while pos <= end - 12:
        key = data[pos:pos+4]
        ref = seen.get(key)
        seen[key] = pos
        if ref is None or pos-ref > 65535:
            pos += 1
            continue
        n = 4
        while pos+n < end-5 and data[ref+n] == data[pos+n]:
            n += 1
        literal = pos-anchor
        out.append((min(literal, 15) << 4) | min(n-4, 15))
        if literal >= 15:
            ext(literal-15)
        out.extend(data[anchor:pos])
        out.extend((pos-ref).to_bytes(2, 'little'))
        if n >= 19:
            ext(n-19)
        pos += n
        anchor = pos
    literal = end-anchor
    out.append(min(literal, 15) << 4)
    if literal >= 15:
        ext(literal-15)
    out.extend(data[anchor:])
    return bytes(out)
