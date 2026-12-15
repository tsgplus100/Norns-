#!/usr/bin/env python3
# genera src/font.h: glifos de 8x16 (Latin-1, 32..255) a partir de DejaVu Sans Mono Bold
import sys
from PIL import Image, ImageDraw, ImageFont

ttf = sys.argv[1] if len(sys.argv) > 1 else "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf"
out = sys.argv[2] if len(sys.argv) > 2 else "src/font.h"
f = ImageFont.truetype(ttf, 13)
rows = []
for c in range(32, 256):
    ch = chr(c)
    img = Image.new("L", (8, 16), 0)
    d = ImageDraw.Draw(img)
    if 127 <= c < 160:
        ch = " "
    d.text((0, 1), ch, font=f, fill=255)
    g = []
    for y in range(16):
        b = 0
        for x in range(8):
            if img.getpixel((x, y)) > 110:
                b |= 0x80 >> x
        g.append(b)
    rows.append(g)
with open(out, "w") as o:
    o.write("/* generado por tools/gen_font.py desde DejaVu Sans Mono Bold (licencia Bitstream Vera / DejaVu) */\n")
    o.write("#pragma once\n#include <stdint.h>\nstatic const uint8_t FONT8x16[224][16] = {\n")
    for c, g in zip(range(32, 256), rows):
        o.write("  {" + ",".join("0x%02x" % b for b in g) + "}, /* %d */\n" % c)
    o.write("};\n")
