#!/usr/bin/env python3
"""Prepares splash_logo.png, header_logo.png, and multi-size app.ico from the Aslan geometric logo."""
import io
import struct
from pathlib import Path
from PIL import Image, ImageDraw


def remove_white_bg(img: Image.Image) -> Image.Image:
    """Convert white background to clean anti-aliased alpha while preserving crimson lion."""
    rgba = img.convert("RGBA")
    px = rgba.load()
    w, h = rgba.size
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            # How far from white (255,255,255): red lion has low g & b
            whiteness = min(r, g, b)
            alpha = max(0, min(255, int((255 - whiteness) * 1.15)))
            if alpha == 0:
                px[x, y] = (0, 0, 0, 0)
            else:
                # Boost pure crimson slightly for crisp anti-aliased edges on dark backgrounds
                nr = min(255, int(r * 255 / max(alpha, 1))) if whiteness > 180 else r
                ng = max(0, g - whiteness) if whiteness > 180 else g
                nb = max(0, b - whiteness) if whiteness > 180 else b
                px[x, y] = (nr, ng, nb, alpha)
    return rgba


def trim_transparent(img: Image.Image) -> Image.Image:
    bbox = img.getbbox()
    return img.crop(bbox) if bbox else img


def make_rounded_tile(mark: Image.Image, size: int, bg=(255, 255, 255, 255), pad_ratio=0.14) -> Image.Image:
    tile = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    mask = Image.new("L", (size, size), 0)
    draw = ImageDraw.Draw(mask)
    radius = max(3, int(size * 0.22))
    draw.rounded_rectangle((0, 0, size - 1, size - 1), radius=radius, fill=255)
    bg_layer = Image.new("RGBA", (size, size), bg)
    tile.paste(bg_layer, (0, 0), mask)

    inner = max(1, int(size * (1.0 - 2 * pad_ratio)))
    m_copy = mark.copy()
    m_copy.thumbnail((inner, inner), Image.Resampling.LANCZOS)
    ox = (size - m_copy.width) // 2
    oy = (size - m_copy.height) // 2
    tile.alpha_composite(m_copy, (ox, oy))
    return tile


def build_ico(frames: list[tuple[int, Image.Image]], out_path: Path) -> None:
    png_blobs = []
    for size, img in frames:
        buf = io.BytesIO()
        img.save(buf, format="PNG", optimize=True)
        png_blobs.append((size, buf.getvalue()))

    header = struct.pack("<HHH", 0, 1, len(png_blobs))
    offset = 6 + 16 * len(png_blobs)
    entries = []
    for size, blob in png_blobs:
        wh = 0 if size >= 256 else size
        entries.append(struct.pack("<BBBBHHII", wh, wh, 0, 0, 1, 32, len(blob), offset))
        offset += len(blob)

    out_path.write_bytes(header + b"".join(entries) + b"".join(b for _, b in png_blobs))


def main() -> None:
    root = Path(__file__).resolve().parent.parent
    src_img_path = next((root / "assets").glob("*.png"))
    raw = Image.open(src_img_path).convert("RGBA")
    mark = trim_transparent(remove_white_bg(raw))

    src_dir = root / "src"
    src_dir.mkdir(parents=True, exist_ok=True)

    # 1. Widescreen Splash screen image (704 x 384) on matching dark #12151a canvas
    splash = Image.new("RGBA", (704, 384), (18, 21, 26, 255))
    badge = make_rounded_tile(mark, 260, bg=(255, 255, 255, 255), pad_ratio=0.13)
    splash.alpha_composite(badge, ((704 - badge.width) // 2, (384 - badge.height) // 2))
    splash_path = src_dir / "splash_logo.png"
    splash.save(splash_path, format="PNG", optimize=True)

    # 2. Crisp 52x52 Header Logo badge for dark banner
    header_badge = make_rounded_tile(mark, 52, bg=(255, 255, 255, 255), pad_ratio=0.13)
    header_path = src_dir / "header_logo.png"
    header_badge.save(header_path, format="PNG", optimize=True)

    # 3. Multi-size Windows .ico (16, 32, 48, 64, 256)
    ico_path = src_dir / "app.ico"
    build_ico(
        [(sz, make_rounded_tile(mark, sz, bg=(255, 255, 255, 255), pad_ratio=0.12)) for sz in (16, 32, 48, 64, 256)],
        ico_path,
    )

    print(f"Created {splash_path.name} ({splash_path.stat().st_size} B)")
    print(f"Created {header_path.name} ({header_path.stat().st_size} B)")
    print(f"Created {ico_path.name} ({ico_path.stat().st_size} B)")


if __name__ == "__main__":
    main()
