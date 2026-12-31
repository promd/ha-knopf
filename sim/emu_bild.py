"""Wandelt die BILD-Zeilen der Emulator-Firmware in ein PNG: python emu_bild.py q.log bild.png"""
import re, sys
from PIL import Image
im = Image.new("RGB", (360, 360), "#f0f"); n = 0
for m in re.finditer(rb"BILD (\d+) ([0-9a-f]{1440})", open(sys.argv[1], "rb").read()):
    y, b = int(m[1]), bytes.fromhex(m[2].decode()); n += 1
    for x in range(360):
        c = b[2 * x] << 8 | b[2 * x + 1]
        im.putpixel((x, y), ((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31))
im.save(sys.argv[2]); print(n, "Zeilen")
