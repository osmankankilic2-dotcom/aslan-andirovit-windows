#!/usr/bin/env python3
"""Prepares splash_logo.png, header_logo.png, and multi-size app.ico from the user's logo."""
import io
import struct
from pathlib import Path
from PIL import Image


def build_ico(frames: list[tuple[int, Image.Image]], out_path: Path) -> None:
    png_blobs = []
    for size, img in frames:
        resized = img.resize((size, size), Image.Resampling.LANCZOS)
        buf = io.BytesIO()
        resized.save(buf, format="PNG", optimize=True)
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
    img = Image.open(src_img_path).convert("RGBA")
    w, h = img.size

    src_dir = root / "src"
    src_dir.mkdir(parents=True, exist_ok=True)

    # 1. Splash screen image (704 x 384, exact 11:6 aspect ratio of 1408x768)
    splash = img.resize((704, 384), Image.Resampling.LANCZOS)
    splash_path = src_dir / "splash_logo.png"
    splash.save(splash_path, format="PNG", optimize=True)

    # 2. Tight square crop around Star + Cybernetic Red Lion for small icons & header badge
    cx = w // 2
    lion_size = int(h * 0.64)  # ~491 px
    lion_top = int(h * 0.04)
    lion_crop = img.crop((cx - lion_size // 2, lion_top, cx + lion_size // 2, lion_top + lion_size))

    header_badge = lion_crop.resize((52, 52), Image.Resampling.LANCZOS)
    header_path = src_dir / "header_logo.png"
    header_badge.save(header_path, format="PNG", optimize=True)

    # 3. Full square plaque crop (Star + Lion + ASLAN TECHNOLOGIES) for larger icons
    plaque_size = int(h * 0.96)  # ~737 px
    plaque_top = (h - plaque_size) // 2
    plaque_crop = img.crop((cx - plaque_size // 2, plaque_top, cx + plaque_size // 2, plaque_top + plaque_size))

    ico_path = src_dir / "app.ico"
    build_ico(
        [
            (16, lion_crop),
            (32, lion_crop),
            (48, plaque_crop),
            (64, plaque_crop),
            (256, plaque_crop),
        ],
        ico_path,
    )

    print(f"Created {splash_path.name} ({splash_path.stat().st_size} B)")
    print(f"Created {header_path.name} ({header_path.stat().st_size} B)")
    print(f"Created {ico_path.name} ({ico_path.stat().st_size} B)")


if __name__ == "__main__":
    main()
