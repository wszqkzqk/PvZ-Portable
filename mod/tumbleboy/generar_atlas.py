#!/usr/bin/env python3
"""Recorta las piezas de atlas.webp y genera src/Lawn/TumbleboyAtlas.inc (correr desde la raiz del repo)."""
from PIL import Image, ImageDraw
from scipy import ndimage
import numpy as np

src = np.array(Image.open("mod/tumbleboy/atlas.webp").convert("RGBA"))
labels, _ = ndimage.label(src[:, :, 3] > 40, structure=np.ones((3, 3)))
boxes = ndimage.find_objects(labels)

def piece(x, y):
    """Pieza cuyo rectangulo empieza en (x, y)."""
    for i, s in enumerate(boxes):
        if (s[1].start, s[0].start) == (x, y):
            a = src[s].copy()
            a[labels[s] != i + 1] = 0
            return Image.fromarray(a)
    raise SystemExit(f"no hay pieza en {x},{y}")

def shrink(im, k=0.5):
    return im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS)

arm = piece(615, 140)
can = Image.new("RGBA", (64, 96))
d = ImageDraw.Draw(can)
d.rounded_rectangle([8, 8, 55, 88], 9, fill=(214, 40, 40, 255), outline=(30, 20, 20, 255), width=4)
d.rectangle([12, 38, 51, 58], fill=(245, 240, 225, 255))
d.ellipse([18, 40, 45, 56], fill=(240, 170, 30, 255))
d.rounded_rectangle([12, 4, 51, 16], 5, fill=(200, 205, 210, 255), outline=(30, 20, 20, 255), width=3)
d.line([17, 22, 17, 76], fill=(255, 130, 120, 255), width=4)

pieces = {
    "HEAD": shrink(piece(13, 96), 0.6),
    "JAW": shrink(piece(69, 226), 0.6),
    "BODY": shrink(piece(248, 131), 0.6),
    "UPPERARM": shrink(arm.crop((0, 0, arm.width, 50)), 0.6),
    "LOWERARM": shrink(arm.crop((0, 46, arm.width, arm.height)), 0.6),
    "HAND": shrink(piece(507, 247), 0.6),
    "UPPERLEG": shrink(piece(253, 275), 0.6),
    "LOWERLEG": shrink(piece(223, 343), 0.6),
    "SHOE": shrink(piece(284, 444), 0.6),
    "BOARD": shrink(piece(398, 416), 0.5),
    "CAN": can.rotate(-35, Image.BICUBIC, expand=True).resize((24, 28), Image.LANCZOS),
}

width, x, y, row, rects = 256, 0, 0, 0, {}
for name, im in pieces.items():
    if x + im.width > width:
        x, y, row = 0, y + row + 2, 0
    rects[name] = (x, y, im.width, im.height)
    x, row = x + im.width + 2, max(row, im.height)
atlas = Image.new("RGBA", (width, y + row))
for name, im in pieces.items():
    atlas.paste(im, rects[name][:2])

a = np.array(atlas).astype(np.uint32)
argb = ((a[:, :, 3] << 24) | (a[:, :, 0] << 16) | (a[:, :, 1] << 8) | a[:, :, 2]).ravel()
argb[(argb >> 24) == 0] = 0
with open("src/Lawn/TumbleboyAtlas.inc", "w") as f:
    f.write("// Generado por mod/tumbleboy/generar_atlas.py (ARGB)\n")
    for i in range(0, len(argb), 8):
        f.write("\t" + "".join(f"0x{v:08X}," for v in argb[i:i + 8]) + "\n")
atlas.save("/tmp/w/tatlas.png")
print(atlas.size)
for n, r in rects.items():
    print(n, r)
