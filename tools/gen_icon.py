#!/usr/bin/env python
# Generates assets/app.ico (16x16, 32x32, 48x48, 256x256) using pure stdlib zlib+struct.
import math
import os
import struct
import zlib


def make_png(size):
    rows = []
    cx = (size - 1) * 0.5
    cy = (size - 1) * 0.5
    r_outer = size * 0.46
    r_inner = size * 0.42

    for y in range(size):
        row = bytearray([0])  # filter type 0
        for x in range(size):
            dx = x - cx
            dy = y - cy
            dist = math.sqrt(dx * dx + dy * dy)

            # Rounded-square / circle badge background
            ax = abs(dx) / (size * 0.46)
            ay = abs(dy) / (size * 0.46)
            # Superellipse (squircle) p=3.5
            squircle = (ax ** 3.5 + ay ** 3.5) ** (1.0 / 3.5)

            if squircle > 1.03:
                row.extend((0, 0, 0, 0))
                continue

            alpha = 255
            if squircle > 0.96:
                alpha = int(max(0.0, min(1.0, (1.03 - squircle) / 0.07)) * 255.0)

            # Purple gradient (#9B4DCA -> #5E2B97)
            t = (x + y) / float(max(1, 2 * (size - 1)))
            bg_r = int(155 * (1.0 - t) + 84 * t)
            bg_g = int(77 * (1.0 - t) + 38 * t)
            bg_b = int(202 * (1.0 - t) + 158 * t)

            # Subtle inner highlight ring
            if 0.88 <= squircle <= 0.95:
                bg_r = min(255, bg_r + 22)
                bg_g = min(255, bg_g + 18)
                bg_b = min(255, bg_b + 25)

            # Draw stylized white feather / quill + capture frame accent
            nx = dx / float(size)
            ny = dy / float(size)

            # Feather diagonal axis from bottom-left (-0.24, +0.26) to top-right (+0.26, -0.26)
            # Rotate by -45 deg: u along feather, v perpendicular
            u = (nx - ny) * 0.7071
            v = (nx + ny) * 0.7071

            in_feather = False
            # Feather blade profile: u in [-0.30, 0.33]
            if -0.28 <= u <= 0.34:
                # Width varies smoothly along u
                s = (u + 0.28) / 0.62
                half_w = 0.145 * math.sin(math.pi * (s ** 0.75)) + 0.015
                if abs(v - 0.02 * math.sin(s * math.pi)) <= half_w:
                    # Small notch on one side for feather look
                    if not (0.04 <= u <= 0.10 and v > half_w * 0.35):
                        in_feather = True
            # Quill stem extending down-left
            if -0.36 <= u <= 0.24 and abs(v) <= 0.018:
                in_feather = True

            # Small golden capture sparkle at top-left
            sx = nx + 0.21
            sy = ny + 0.21
            sparkle = (abs(sx) < 0.09 and abs(sy) < 0.022) or (abs(sy) < 0.09 and abs(sx) < 0.022)

            if in_feather:
                r, g, b = 255, 255, 255
                if abs(v) <= 0.016 and u > -0.24:
                    r, g, b = 228, 208, 248
            elif sparkle:
                r, g, b = 255, 214, 70
            else:
                r, g, b = bg_r, bg_g, bg_b

            row.extend((r, g, b, alpha))
        rows.append(bytes(row))

    raw = b"".join(rows)
    compressed = zlib.compress(raw, 9)

    def chunk(tag, data):
        return (
            struct.pack(">I", len(data))
            + tag
            + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        )

    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", compressed) + chunk(b"IEND", b"")


def write_ico(out_path):
    sizes = [16, 32, 48, 256]
    pngs = [make_png(s) for s in sizes]
    count = len(sizes)
    header = struct.pack("<HHH", 0, 1, count)
    offset = 6 + 16 * count
    entries = bytearray()
    for s, data in zip(sizes, pngs):
        dim = 0 if s == 256 else s
        entries.extend(struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(data), offset))
        offset += len(data)

    with open(out_path, "wb") as f:
        f.write(header)
        f.write(bytes(entries))
        for data in pngs:
            f.write(data)


if __name__ == "__main__":
    script_dir = os.path.dirname(os.path.abspath(__file__))
    assets_dir = os.path.join(os.path.dirname(script_dir), "assets")
    out_ico = os.path.join(assets_dir, "app.ico")
    out_png = os.path.join(assets_dir, "openlightshot.png")
    write_ico(out_ico)
    with open(out_png, "wb") as f:
        f.write(make_png(256))
    print("Generated:", out_ico, out_png)
