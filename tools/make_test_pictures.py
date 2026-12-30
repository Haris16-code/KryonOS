#!/usr/bin/env python3
"""
KryonOS test pictures
---------------------
Usage:
    python tools/make_test_pictures.py

Writes the pictures of test/JS-Runtime-Apps/com.kryonos.imagetest. All of them show the pattern that the app draws below
them with fillRect(): blocks of eight colours inside a frame of one pixel. Every line of a PNG uses the next
of the five PNG filters. Pillow is needed for the JPEG picture only.
"""

import os
import struct
import zlib

FOLDER = os.path.join(os.path.dirname(__file__), "..", "test", "JS-Runtime-Apps", "com.kryonos.imagetest", "pictures")
HEIGHT = 32
TRANSPARENT = 6
COLOURS = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255),
           (200, 100, 48), (16, 132, 72), (0, 0, 0), (248, 252, 0)]
GREYS = [(v, v, v) for v in range(0, 253, 36)]
FRAME = 8  # the index after the eight colours
FRAME_COLOUR = (255, 0, 255)


def index_at(x, y, width, block=8, frame=True):
    """Which colour the pattern has at x, y: 0 to 7, or FRAME."""
    if frame and (x in (0, width - 1) or y in (0, HEIGHT - 1)):
        return FRAME
    column, row = x // block, y // block
    return (column + 3 * row + column // 8) % 8


def rows(width, pixel, **pattern):
    """The picture line by line, with pixel(index) giving the bytes of one pixel."""
    return [b"".join(pixel(index_at(x, y, width, **pattern)) for x in range(width)) for y in range(HEIGHT)]


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    return a if pa <= pb and pa <= pc else (b if pb <= pc else c)


def write_png(name, width, colour_type, depth, lines, extra=b""):
    bytes_per_pixel = max(1, {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[colour_type] * depth // 8)
    data = b""
    above = bytes(len(lines[0]))
    for y, line in enumerate(lines):
        left = bytes(bytes_per_pixel) + line
        corner = bytes(bytes_per_pixel) + above
        guess = [lambda i: 0, lambda i: left[i], lambda i: above[i], lambda i: (left[i] + above[i]) // 2,
                 lambda i: paeth(left[i], above[i], corner[i])][y % 5]
        data += bytes([y % 5]) + bytes((v - guess(i)) & 0xFF for i, v in enumerate(line))
        above = line

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    save(name, b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, HEIGHT, depth, colour_type, 0, 0, 0)) +
         extra + chunk(b"IDAT", zlib.compress(data, 9)) + chunk(b"IEND", b""))


def palette_chunks(transparent):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    out = chunk(b"PLTE", b"".join(bytes(c) for c in COLOURS + [FRAME_COLOUR]))
    if transparent:
        out += chunk(b"tRNS", bytes(0 if i == TRANSPARENT else 255 for i in range(9)))
    return out


def write_bmp(name, width, bits, pixel, top_down=False):
    lines = rows(width, pixel)
    if not top_down:
        lines.reverse()
    lines = [line + bytes(-len(line) % 4) for line in lines]
    data = b"".join(lines)
    masks = struct.pack("<III", 0xF800, 0x07E0, 0x001F) if bits == 16 else b""
    start = 14 + 40 + len(masks)
    header = struct.pack("<IiiHHIIiiII", 40, width, -HEIGHT if top_down else HEIGHT, 1, bits, 3 if bits == 16 else 0,
                         len(data), 2835, 2835, 0, 0)
    save(name, b"BM" + struct.pack("<IHHI", start + len(data), 0, 0, start) + header + masks + data)


def save(name, data):
    with open(os.path.join(FOLDER, name), "wb") as f:
        f.write(data)
    print(f"{name}: {len(data)} bytes")


def main():
    os.makedirs(FOLDER, exist_ok=True)
    all_colours = COLOURS + [FRAME_COLOUR]
    greys = GREYS + [(255, 255, 255)]

    def rgb(i): return bytes(all_colours[i])
    def bgr(i): return bytes(reversed(all_colours[i]))
    def rgba(i): return bytes(all_colours[i]) + bytes([0 if i == TRANSPARENT else 255])

    for width in (200, 500, 800):
        write_png(f"rgb_{width}.png", width, 2, 8, rows(width, rgb))
    for width in (200, 320, 800):
        write_png(f"rgba_{width}.png", width, 6, 8, rows(width, rgba))
    write_png("rgba_half_200.png", 200, 6, 8, rows(200, lambda i: rgb(i) + bytes([128]), frame=False))
    write_png("grey_200.png", 200, 0, 8, rows(200, lambda i: bytes([greys[i][0]])))
    write_png("grey_alpha_200.png", 200, 4, 8, rows(200, lambda i: bytes([greys[i][0], 0 if i == TRANSPARENT else 255])))
    write_png("palette_200.png", 200, 3, 8, rows(200, lambda i: bytes([i])), palette_chunks(False))
    write_png("palette_600.png", 600, 3, 8, rows(600, lambda i: bytes([i])), palette_chunks(True))

    # Two pixels in a byte; the last byte of the odd width is half used
    lines = [line + bytes(1) for line in rows(201, lambda i: bytes([i]))]
    write_png("palette_16_201.png", 201, 3, 4,
              [bytes(line[x] << 4 | line[x + 1] for x in range(0, 201, 2)) for line in lines], palette_chunks(False))

    def rgb565(i):
        r, g, b = all_colours[i]
        return struct.pack("<H", (r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3)
    write_bmp("bmp24_201.bmp", 201, 24, bgr)
    write_bmp("bmp24_500.bmp", 500, 24, bgr)
    write_bmp("bmp32_200.bmp", 200, 32, lambda i: bgr(i) + b"\xff", top_down=True)
    write_bmp("bmp16_201.bmp", 201, 16, rgb565)

    save("broken.png", b"\x89PNG\r\n\x1a\nThis is not a picture.\n")

    from PIL import Image
    picture = Image.frombytes("RGB", (192, HEIGHT), b"".join(rows(192, rgb, block=16, frame=False)))
    picture.save(os.path.join(FOLDER, "jpeg_192.jpg"), quality=95)
    print("jpeg_192.jpg")


if __name__ == "__main__":
    main()
