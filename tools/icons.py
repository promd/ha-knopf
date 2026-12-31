"""Rendert die App-Symbole als LVGL-Bilder (ARGB8888)."""
import io, cairosvg
from PIL import Image
S=128
I=[('covers','#6cc3f5','M-24 -26H24M-20 -14H20M-20 -2H20M-20 10H20M0 10V26'),
('light','#ffc94d','M-10 14C-10 4 -20 0 -20 -12A20 20 0 0 1 20 -12C20 0 10 4 10 14ZM-8 25H8'),
('awning','#ff8a5c','M-22 -22H22L28 4H-28ZM-10 -22L-12 4M10 -22L12 4M-22 4V26M22 4V26'),
('climate','#8fd6b4','M-7 8V-20A7 7 0 0 1 7 -20V8A13 13 0 1 1 -7 8ZM0 -8V16'),
('energy','#c9b6f2','M6 -28L-16 4H0L-6 28L16 -4H0Z'),
('power','#ffc94d','M0 -26V-4M-14 -18A22 22 0 1 0 14 -18'),
('play','#c9b6f2','M-14 -22L22 0L-14 22Z'),
('lock','#8fd6b4','M-20 -4H20V24H-20ZM-12 -4V-12A12 12 0 0 1 12 -12V-4M0 6V14'),
('home','#6cc3f5','M-26 0L0 -24L26 0M-18 -6V24H18V-6M0 24V10'),
('sofa','#f29cb4','M-18 -4V-14A6 6 0 0 1 -12 -20H12A6 6 0 0 1 18 -14V-4M-28 -2A5 5 0 0 1 -18 -2V6H18V-2A5 5 0 0 1 28 -2V18H-28ZM-20 18V25M20 18V25'),
('bed','#a9b8f5','M-28 -18V22M-28 12H28V22M28 12V4A8 8 0 0 0 20 -4H-6V12M-17 -2A5 5 0 1 0 -17 -2.1'),
('leaf','#9fd37a','M-20 24C-20 0 -8 -2 6 -4M-14 8C-30 -14 -4 -26 24 -24C26 2 8 22 -14 8Z'),
('car','#ff9f7a','M-28 16V2L-20 -2L-14 -16H14L20 -2L28 2V16ZM-20 -2H20M-18 16V22M18 16V22M-18 7H-14M14 7H18'),
('music','#f59ac0','M-11 18V-18L18 -24V12M-11 -8L18 -14M-11 18A7 6 0 1 1 -25 18A7 6 0 1 1 -11 18M18 12A7 6 0 1 1 4 12A7 6 0 1 1 18 12'),
('gear','#b9c8d1','M0 -9A9 9 0 1 0 0.1 -9M0 -26V-19M0 26V19M-26 0H-19M26 0H19M-18.4 -18.4L-13.4 -13.4M18.4 18.4L13.4 13.4M-18.4 18.4L-13.4 13.4M18.4 -18.4L13.4 -13.4M0 -19A19 19 0 1 0 0.1 -19')]
o=['/* Erzeugt von tools/icons.py */','#include "lvgl.h"']
for n,c,d in I:
    svg=f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-55.8 -55.8 111.6 111.6" width="{S}" height="{S}"><circle r="54" fill="{c}"/><path d="{d}" stroke="#10202b" stroke-width="6" stroke-linecap="round" stroke-linejoin="round" fill="none"/></svg>'
    im=Image.open(io.BytesIO(cairosvg.svg2png(svg.encode()))).convert('RGBA')
    b=bytearray()
    for r,g,bl,a in im.get_flattened_data(): b+=bytes((bl,g,r,a))
    o.append(f'static const uint8_t {n}_map[] = {{'+','.join(map(str,b))+'};')
    o.append(f'const lv_image_dsc_t icon_{n} = {{.header = {{.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888, .w = {S}, .h = {S}, .stride = {S*4}}}, .data_size = sizeof({n}_map), .data = {n}_map}};')
open('../components/ui/icons.c','w').write('\n'.join(o)+'\n')
