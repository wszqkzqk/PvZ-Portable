#!/usr/bin/env python3
"""Genera src/Lawn/EditionSubtitle.inc (texto propio, no usa graficos del juego). Correr desde la raiz del repo."""
import sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont
import numpy as np

SCALE = 3  # se dibuja a 1/3, asi sigue nitido en pantallas grandes
FONT = sys.argv[1] if len(sys.argv) > 1 else "/usr/share/fonts/truetype/google-fonts/Poppins-Bold.ttf"
TEXT = "PC: COMMUNITY EDITION"

font = ImageFont.truetype(FONT, 26 * SCALE)
stroke = 3 * SCALE
box = ImageDraw.Draw(Image.new("L", (1, 1))).textbbox((0, 0), TEXT, font=font, stroke_width=stroke)
w, h = box[2] - box[0] + 4 * SCALE, box[3] - box[1] + 5 * SCALE
w, h = w + (-w % SCALE), h + (-h % SCALE)
origin = (2 * SCALE - box[0], 1 * SCALE - box[1])

def mask(width, offset=(0, 0)):
    m = Image.new("L", (w, h))
    ImageDraw.Draw(m).text((origin[0] + offset[0], origin[1] + offset[1]), TEXT, font=font,
                           fill=255, stroke_width=width, stroke_fill=255)
    return m

img = Image.new("RGBA", (w, h))
img.paste((0, 0, 0, 150), mask=mask(stroke, (SCALE, 2 * SCALE)).filter(ImageFilter.GaussianBlur(SCALE)))
img.paste((25, 45, 15, 255), mask=mask(stroke))
# degrade verde como las letras de PLANTS
t = np.clip((np.arange(h) - h * 0.2) / (h * 0.55), 0, 1)[:, None, None]
grad = (1 - t) * np.array([214, 250, 90]) + t * np.array([70, 160, 25])
fill = Image.fromarray(np.repeat(grad, w, axis=1).astype(np.uint8), "RGB")
img.paste(fill, mask=mask(0))

img.save("mod/logo/subtitulo.png")
a = np.array(img).astype(np.uint32)
argb = ((a[:, :, 3] << 24) | (a[:, :, 0] << 16) | (a[:, :, 1] << 8) | a[:, :, 2]).ravel()
argb[(argb >> 24) == 0] = 0
with open("src/Lawn/EditionSubtitle.inc", "w") as f:
    f.write("// Generado por mod/logo/generar_subtitulo.py (ARGB)\n")
    for i in range(0, len(argb), 8):
        f.write("\t" + "".join(f"0x{v:08X}," for v in argb[i:i + 8]) + "\n")
with open("src/Lawn/EditionSubtitleSize.inc", "w") as f:
    f.write(f"constexpr int SUBTITLE_WIDTH = {w};\nconstexpr int SUBTITLE_HEIGHT = {h};\nconstexpr int SUBTITLE_SCALE = {SCALE};\n")
print(w, h)
