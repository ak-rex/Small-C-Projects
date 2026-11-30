#!/usr/bin/env python3
import argparse
from PIL import Image

ap = argparse.ArgumentParser()
ap.add_argument("png"); ap.add_argument("out"); ap.add_argument("symbol")
ap.add_argument("--color"); ap.add_argument("--height", type=int)
a = ap.parse_args()

im = Image.open(a.png).convert("RGBA")
im = im.crop(im.getbbox())
if a.height:
    im = im.resize((round(im.width * a.height / im.height), a.height), Image.LANCZOS)
if a.color:
    r, g, b = (int(v) for v in a.color.split(","))
    alpha = im.getchannel("A")
    im = Image.new("RGBA", im.size, (r, g, b, 255)); im.putalpha(alpha)

w, h = im.size
data = bytearray()
for p in im.getdata():
    data += bytes((p[2], p[1], p[0], p[3]))

with open(a.out, "w") as f:
    f.write("#include \"lvgl.h\"\n\n")
    f.write(f"static const uint8_t {a.symbol}_map[] = {{\n")
    for i in range(0, len(data), 24):
        f.write("    " + ", ".join(f"0x{x:02x}" for x in data[i:i+24]) + ",\n")
    f.write("};\n\n")
    f.write(f"const lv_image_dsc_t {a.symbol} = {{\n"
            f"    .header.magic = LV_IMAGE_HEADER_MAGIC,\n"
            f"    .header.cf = LV_COLOR_FORMAT_ARGB8888,\n"
            f"    .header.w = {w},\n    .header.h = {h},\n    .header.stride = {w * 4},\n"
            f"    .data_size = sizeof({a.symbol}_map),\n    .data = {a.symbol}_map,\n}};\n")
print(f"{a.symbol}: {w}x{h} ARGB8888, {len(data)} bytes")
