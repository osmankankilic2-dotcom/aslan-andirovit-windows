#!/usr/bin/env python3
"""Generates a multi-size Windows .ico file with PNG frames for AslanAndirovit."""
import math
import struct
import zlib
from pathlib import Path


def make_png(size: int) -> bytes:
    rows = []
    cx = (size - 1) / 2.0
    cy = (size - 1) / 2.0
    rad = size * 0.44
    corner = size * 0.22

    for y in range(size):
        row = bytearray([0])  # filter type 0
        for x in range(size):
            # Rounded square signed distance
            dx = max(abs(x - cx) - (rad - corner), 0.0)
            dy = max(abs(y - cy) - (rad - corner), 0.0)
            dist = math.hypot(dx, dy) - corner

            if dist > 0.8:
                row.extend((0, 0, 0, 0))
                continue

            alpha = 255 if dist < -0.5 else int(255 * (0.8 - dist) / 1.3)
            # Dark slate-emerald gradient background
            t = y / max(size - 1, 1)
            r = int(18 + 12 * (1 - t))
            g = int(42 + 28 * (1 - t))
            b = int(58 + 20 * (1 - t))

            nx = (x - cx) / (size * 0.5)
            ny = (y - cy) / (size * 0.5)

            # Android head dome (upper semicircle centered at ny = -0.05)
            in_head = (ny <= 0.02 and ny >= -0.46 and (nx * nx + (ny + 0.02) ** 2) <= 0.44 ** 2)
            # Antennas
            ant_l = abs((nx + 0.24) - (ny + 0.36) * 0.55) < 0.045 and -0.64 <= ny <= -0.34
            ant_r = abs((nx - 0.24) + (ny + 0.36) * 0.55) < 0.045 and -0.64 <= ny <= -0.34
            # Body rounded rect (ny from 0.08 to 0.58)
            in_body = (-0.42 <= nx <= 0.42 and 0.08 <= ny <= 0.56)

            # Eyes cutout
            eye_l = (nx + 0.18) ** 2 + (ny + 0.20) ** 2 <= 0.055 ** 2
            eye_r = (nx - 0.18) ** 2 + (ny + 0.20) ** 2 <= 0.055 ** 2

            # Stylized 'A' chevron inside body
            in_a_left = abs((nx + 0.11) + (ny - 0.32) * 0.48) < 0.048 and 0.16 <= ny <= 0.48
            in_a_right = abs((nx - 0.11) - (ny - 0.32) * 0.48) < 0.048 and 0.16 <= ny <= 0.48
            in_a_bar = abs(ny - 0.37) < 0.042 and -0.14 <= nx <= 0.14

            if (in_head or ant_l or ant_r or in_body) and not (eye_l or eye_r):
                if in_a_left or in_a_right or in_a_bar:
                    r, g, b = 20, 45, 58
                else:
                    # Vibrant Android green
                    r, g, b = 61, 220, 132

            row.extend((r, g, b, alpha))
        rows.append(bytes(row))

    raw = b"".join(rows)

    def chunk(tag: bytes, data: bytes) -> bytes:
        return (
            struct.pack(">I", len(data))
            + tag
            + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        )

    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    idat = zlib.compress(raw, 9)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")


def main() -> None:
    sizes = [16, 32, 48, 64, 256]
    pngs = [make_png(s) for s in sizes]
    header = struct.pack("<HHH", 0, 1, len(sizes))
    offset = 6 + 16 * len(sizes)
    entries = []
    for s, p in zip(sizes, pngs):
        wh = 0 if s == 256 else s
        entries.append(struct.pack("<BBBBHHII", wh, wh, 0, 0, 1, 32, len(p), offset))
        offset += len(p)

    out = Path(__file__).resolve().parent.parent / "src" / "app.ico"
    out.write_bytes(header + b"".join(entries) + b"".join(pngs))
    print(f"Generated {out} ({out.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
