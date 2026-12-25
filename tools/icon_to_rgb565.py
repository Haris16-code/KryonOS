#!/usr/bin/env python3
"""
KryonOS App Icon to Raw RGB565 Converter
----------------------------------------
Usage:
    python tools/icon_to_rgb565.py <input_image> <output.raw> [--size 64] [--pad 0] [--k565]

Description:
    Converts a PNG, JPG, BMP, WebP, or SVG icon into a 16-bit little-endian
    Raw RGB565 (.raw) or K565 (.bin) file for KryonOS Home (LauncherUI).
    Transparent pixels (alpha < 128) map to 0x0000 (transparent colorkey) so
    the icon blends cleanly over the app's "iconBg" hex tile in app.json.
"""

import argparse
import io
import os
import struct
import sys
from PIL import Image


def rgb888_to_rgb565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def load_image_rgba(path: str, size: int) -> Image.Image:
    ext = os.path.splitext(path)[1].lower()
    if ext == ".svg":
        try:
            import cairosvg  # type: ignore
            png_bytes = cairosvg.svg2png(url=path, output_width=size, output_height=size)
            return Image.open(io.BytesIO(png_bytes)).convert("RGBA")
        except ImportError:
            try:
                from svglib.svglib import svg2rlg  # type: ignore
                from reportlab.graphics import renderPM  # type: ignore
                drawing = svg2rlg(path)
                png_bytes = renderPM.drawToString(drawing, fmt="PNG")
                return Image.open(io.BytesIO(png_bytes)).convert("RGBA")
            except ImportError:
                print(
                    "Error: SVG input requires 'cairosvg' or 'svglib'+'reportlab'. "
                    "Install with: pip install cairosvg  (or export to PNG first).",
                    file=sys.stderr,
                )
                sys.exit(1)
    return Image.open(path).convert("RGBA")


def convert_icon(input_path: str, output_path: str, size: int = 64, pad: int = 0, k565: bool = False) -> None:
    if size not in (32, 48, 64) and not k565:
        print(f"Warning: {size}x{size} raw icons without --k565 may not match standard 64/48/32 sizes.", file=sys.stderr)

    inner = max(1, size - pad * 2)
    im = load_image_rgba(input_path, inner)
    im_resized = im.resize((inner, inner), Image.Resampling.LANCZOS)

    canvas = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    canvas.paste(im_resized, (pad, pad), im_resized)

    buf = bytearray()
    if k565:
        buf.extend(b"K565")
        buf.extend(struct.pack("<HH", size, size))

    for y in range(size):
        for x in range(size):
            r, g, b, a = canvas.getpixel((x, y))
            if a < 128:
                c565 = 0x0000
            else:
                c565 = rgb888_to_rgb565(r, g, b)
                if c565 == 0x0000:
                    # Keep opaque black artwork distinct from the 0x0000 transparent colorkey
                    c565 = 0x0821
            buf.extend(struct.pack("<H", c565))

    out_dir = os.path.dirname(os.path.abspath(output_path))
    if out_dir and not os.path.exists(out_dir):
        os.makedirs(out_dir, exist_ok=True)

    with open(output_path, "wb") as f:
        f.write(buf)

    fmt = "K565 .bin" if k565 else "Raw RGB565 .raw"
    print(f"Created {output_path} ({fmt}, {size}x{size}, {len(buf)} bytes)")


def main() -> None:
    parser = argparse.ArgumentParser(description="Convert PNG/JPG/SVG app icon to KryonOS Raw RGB565.")
    parser.add_argument("input", help="Input image path (.png, .jpg, .webp, .bmp, .svg)")
    parser.add_argument("output", help="Output icon path (e.g. assets/icon.raw or assets/icon.bin)")
    parser.add_argument("--size", type=int, default=64, help="Output width & height in pixels (default: 64)")
    parser.add_argument("--pad", type=int, default=0, help="Inner padding in pixels on each side (default: 0)")
    parser.add_argument("--k565", action="store_true", help="Prepend 8-byte K565 header (recommended for .bin)")
    args = parser.parse_args()

    convert_icon(args.input, args.output, size=args.size, pad=args.pad, k565=args.k565)


if __name__ == "__main__":
    main()
