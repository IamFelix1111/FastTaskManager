#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 IamFelix1111
# SPDX-License-Identifier: LGPL-3.0-or-later
"""Generate src/app.ico with nothing but the Python standard library.

The icon (a rounded tile with an activity pulse) is drawn as supersampled
vector shapes, every size is encoded as PNG and packed into an ICO container.
The result is committed to the repository, so a normal build never needs this
script; run it only when you want to tweak the artwork:

    python tools/make_icon.py
"""
import math
import struct
import zlib
from pathlib import Path

SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)

PULSE = (
    (0.13, 0.50), (0.29, 0.50), (0.385, 0.26), (0.475, 0.76), (0.565, 0.50),
    (0.68, 0.50), (0.75, 0.40), (0.82, 0.50), (0.90, 0.50),
)


def clamp(value, lo=0.0, hi=1.0):
    return lo if value < lo else hi if value > hi else value


def sd_round_box(x, y, radius):
    """Signed distance to a rounded tile centred in the unit square."""
    half, r = 0.47, radius
    qx = abs(x - 0.5) - (half - r)
    qy = abs(y - 0.5) - (half - r)
    return math.hypot(max(qx, 0.0), max(qy, 0.0)) + min(max(qx, qy), 0.0) - r


def sd_polyline(x, y, points):
    best = 1e9
    for (ax, ay), (bx, by) in zip(points, points[1:]):
        abx, aby = bx - ax, by - ay
        t = clamp(((x - ax) * abx + (y - ay) * aby) / (abx * abx + aby * aby))
        best = min(best, math.hypot(x - ax - abx * t, y - ay - aby * t))
    return best


def shade(x, y, stroke):
    """Colour of a point of the unit square as (r, g, b, a) floats in 0..1."""
    if sd_round_box(x, y, 0.21) > 0.0:
        return (0.0, 0.0, 0.0, 0.0)

    # vertical gradient: vivid blue on top, deep blue at the bottom
    r = 0x30 + (0x0A - 0x30) * y
    g = 0x93 + (0x3A - 0x93) * y
    b = 0xF4 + (0x96 - 0xF4) * y

    # faint grid lines give it a "monitor" feel
    for c in (0.33, 0.67):
        if abs(x - c) < 0.006:
            r, g, b = (v + (255 - v) * 0.13 for v in (r, g, b))
        if abs(y - c) < 0.006:
            r, g, b = (v + (255 - v) * 0.13 for v in (r, g, b))

    d = sd_polyline(x, y, PULSE)
    if d < stroke * 1.9:                       # soft glow underneath the pulse
        k = (1 - d / (stroke * 1.9)) * 0.45
        r, g, b = (v + (target - v) * k for v, target in zip((r, g, b), (120, 200, 255)))
    if d < stroke:                            # the pulse itself
        r, g, b = 255.0, 255.0, 255.0
    return (r, g, b, 255.0)


def render(size, ss, stroke):
    """Return size*size*4 RGBA bytes, averaging ss*ss samples per pixel."""
    out = bytearray(size * size * 4)
    inv = 1.0 / (size * ss)
    n = ss * ss
    for py in range(size):
        for px in range(size):
            r = g = b = a = 0.0
            for sy in range(ss):
                for sx in range(ss):
                    cr, cg, cb, ca = shade((px * ss + sx + 0.5) * inv, (py * ss + sy + 0.5) * inv, stroke)
                    r += cr * ca
                    g += cg * ca
                    b += cb * ca
                    a += ca
            o = (py * size + px) * 4
            if a > 0.0:
                out[o] = int(round(r / a))
                out[o + 1] = int(round(g / a))
                out[o + 2] = int(round(b / a))
                out[o + 3] = int(round(a / n))
    return bytes(out)


def png_rgba(size, rgba):
    raw = b"".join(b"\x00" + rgba[y * size * 4:(y + 1) * size * 4] for y in range(size))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9))
            + chunk(b"IEND", b""))


def build_ico(path):
    images = []
    for size in SIZES:
        ss = 4 if size <= 48 else 2
        stroke = 0.085 if size <= 24 else 0.062
        images.append(png_rgba(size, render(size, ss, stroke)))
        print(f"  {size:3d}px  {len(images[-1]):6d} bytes")

    header = struct.pack("<HHH", 0, 1, len(SIZES))
    offset = 6 + 16 * len(SIZES)
    entries = b""
    for size, img in zip(SIZES, images):
        entries += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(img), offset)
        offset += len(img)
    path.write_bytes(header + entries + b"".join(images))
    print(f"wrote {path} ({offset} bytes)")


if __name__ == "__main__":
    build_ico(Path(__file__).resolve().parent.parent / "src" / "app.ico")
