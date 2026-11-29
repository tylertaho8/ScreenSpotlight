#!/usr/bin/env python3
"""Generate crisp multi-resolution PNG-in-ICO tray icons (active & paused) using Python stdlib only."""

import math
import os
import struct
import zlib


def make_png(size: int, active: bool) -> bytes:
    raw = bytearray()
    cx = cy = (size - 1) / 2.0
    r_outer = size * 0.18
    pad = max(1, round(size * 0.06))
    border = max(2, round(size * 0.11))
    inner_pad = max(3, round(size * 0.22))

    for y in range(size):
        raw.append(0)
        for x in range(size):
            bx = (size - 1) / 2.0 - pad - r_outer
            dx = abs(x - cx) - bx
            dy = abs(y - cy) - bx
            dist = math.hypot(max(dx, 0.0), max(dy, 0.0)) + min(max(dx, dy), 0.0) - r_outer
            if dist > 0.75:
                raw.extend((0, 0, 0, 0))
                continue

            alpha = int(max(0.0, min(1.0, 0.75 - dist)) * 255)
            r, g, b = (28, 32, 42) if active else (46, 48, 54)

            in_outer = (inner_pad <= x <= size - 1 - inner_pad) and (inner_pad <= y <= size - 1 - inner_pad)
            in_inner = (
                inner_pad + border <= x <= size - 1 - inner_pad - border
                and inner_pad + border <= y <= size - 1 - inner_pad - border
            )
            if in_outer and not in_inner:
                r, g, b = (255, 215, 0) if active else (150, 155, 165)
            elif in_inner:
                r, g, b = (62, 74, 96) if active else (62, 64, 70)

            if not active:
                d_slash = abs(x - y) / math.sqrt(2.0)
                if d_slash <= max(1.1, size * 0.055) and pad + 2 <= x <= size - 1 - pad - 2:
                    r, g, b = (210, 85, 85)

            raw.extend((r, g, b, alpha))

    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")


def write_ico(path: str, active: bool) -> None:
    sizes = [16, 32, 48, 256]
    pngs = [make_png(s, active) for s in sizes]
    out = bytearray(struct.pack("<HHH", 0, 1, len(sizes)))
    offset = 6 + 16 * len(sizes)
    for s, data in zip(sizes, pngs):
        w = 0 if s == 256 else s
        out.extend(struct.pack("<BBBBHHII", w, w, 0, 0, 1, 32, len(data), offset))
        offset += len(data)
    for data in pngs:
        out.extend(data)
    with open(path, "wb") as f:
        f.write(out)


if __name__ == "__main__":
    assets_dir = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", "assets"))
    os.makedirs(assets_dir, exist_ok=True)
    write_ico(os.path.join(assets_dir, "app.ico"), True)
    write_ico(os.path.join(assets_dir, "app_paused.ico"), False)
    print(f"Generated app.ico & app_paused.ico in {assets_dir}")
