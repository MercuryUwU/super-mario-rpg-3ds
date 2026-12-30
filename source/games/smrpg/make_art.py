#!/usr/bin/env python3
"""Menu art. make_art.py COVER TITLE_FRAME OUT_DIR

COVER: the US box, 512 px wide (libretro-thumbnails, Super Nintendo, "Super Mario RPG - Legend of the Seven Stars (USA)").
TITLE_FRAME: a 256x224 shot of the title screen from the PC test build (frame 1700, with START held at 1500).
Writes icon.png (48x48, Mario, Peach and Bowser as they stand on the cover) and banner.png (256x128, the title
screen's logo cut out, with a shadow)."""
import sys
import numpy as np
from PIL import Image, ImageFilter
from scipy import ndimage as nd

cover, frame, out = sys.argv[1:4]
Image.open(cover).convert("RGB").crop((170, 20, 430, 280)).resize((48, 48), Image.LANCZOS).filter(
    ImageFilter.UnsharpMask(0.7, 70, 0)).save(f"{out}/icon.png")

# Logo: the letters are red to yellow, the ribbon under them is grey; the curtain behind is blue.
a = np.asarray(Image.open(frame).convert("RGB")).astype(int)
r, g, b = a[..., 0], a[..., 1], a[..., 2]
warm = (r > 70) & (r > b + 30); warm[86:] = False; warm[:28] = False; warm[:, :58] = False; warm[:, 199:] = False
warm = nd.binary_fill_holes(nd.binary_dilation(warm, iterations=1))
rib = np.zeros_like(warm); rib[87:105, 72:188] = True
mask = warm | rib
lab, n = nd.label(mask, np.ones((3, 3))); size = np.bincount(lab.ravel()); mask &= size[lab] > 60
ys, xs = np.nonzero(mask); box = (xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)
face = Image.fromarray(a.astype("uint8")).crop(box); solid = Image.fromarray((mask * 255).astype("uint8")).crop(box)

S, W, H = 4, 1024, 512
k = min(116 * S / face.height, 240 * S / face.width)
size = (round(face.width * k), round(face.height * k))
face = face.resize(size, Image.LANCZOS).convert("RGBA")
solid = solid.resize(size, Image.LANCZOS).filter(ImageFilter.GaussianBlur(2)).point(lambda v: max(0, min(255, (v - 95) * 4)))
face.putalpha(solid)
x, y, depth = (W - size[0]) // 2 - 4, (H - size[1]) // 2 - 6, 12
canvas = Image.new("RGBA", (W, H))
shadow = Image.new("L", (W, H)); shadow.paste(solid.point(lambda v: v * 170 // 255), (x + depth + 6, y + depth + 8))
canvas.putalpha(shadow.filter(ImageFilter.GaussianBlur(8)))
for d in range(depth, 0, -1):
    t = 1 - d / depth
    canvas.paste(Image.new("RGBA", size, (int(70 + 60 * t), int(6 + 10 * t), 8, 255)), (x + d, y + d), solid)
canvas.alpha_composite(face, (x, y))
canvas.resize((256, 128), Image.LANCZOS).save(f"{out}/banner.png")
