"""
Convert an image to a 128x64 monochrome C bitmap array for SH1106 OLED.
Uses Floyd-Steinberg dithering for best photo quality on 1-bit displays.

SH1106 framebuffer format: fb[page][col], each byte = 8 vertical pixels.
  Page 0 = rows 0..7, page 1 = rows 8..15, etc.
  Bit 0 = top row of page, bit 7 = bottom row.
  A SET bit = pixel ON (white).
"""

from PIL import Image
import sys, os

W, H = 128, 64
INPUT  = sys.argv[1] if len(sys.argv) > 1 else "photo.jpg"
OUTPUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "src", "photo_bitmap.h")

# --- Load & crop-to-fit at 128x64 ---
img = Image.open(INPUT).convert("L")          # grayscale
src_w, src_h = img.size
scale = max(W / src_w, H / src_h)             # cover (crop edges)
new_w, new_h = int(src_w * scale), int(src_h * scale)
img = img.resize((new_w, new_h), Image.LANCZOS)
left = (new_w - W) // 2
top  = (new_h - H) // 2
img = img.crop((left , top , left + W  , top + H ))

# --- Enhance contrast before dithering ---
from PIL import ImageEnhance
img = ImageEnhance.Contrast(img).enhance(1.4)

# --- Floyd-Steinberg dithering (built into Pillow) ---
img = img.convert("1")                        # 1-bit with dithering

# --- Build SH1106 page-column byte array ---
pixels = img.load()
pages = [[0] * W for _ in range(H // 8)]

for y in range(H):
    for x in range(W):
        if pixels[x, y] == 0:                 # black pixel = 0, but on OLED we invert:
            pass                               #   leave bit clear (pixel OFF)
        else:
            pages[y >> 3][x] |= 1 << (y & 7)  # set bit (pixel ON / white)

# --- Write C header ---
with open(OUTPUT, "w") as f:
    f.write("// Auto-generated 128x64 monochrome bitmap for SH1106 OLED\n")
    f.write("// Source: %s\n" % os.path.basename(INPUT))
    f.write("#pragma once\n#include <stdint.h>\n\n")
    f.write("static const uint8_t photo_bitmap[8][128] = {\n")
    for page in range(8):
        f.write("    { // page %d (rows %d..%d)\n        " % (page, page*8, page*8+7))
        for col in range(W):
            f.write("0x%02X" % pages[page][col])
            if col < W - 1:
                f.write(",")
            if (col + 1) % 16 == 0 and col < W - 1:
                f.write("\n        ")
        f.write("\n    },\n")
    f.write("};\n")

print("[OK] Wrote %s  (%d bytes)" % (OUTPUT, os.path.getsize(OUTPUT)))

# --- Also save a preview PNG so we can verify ---
preview_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "preview_128x64.png")
img.save(preview_path)
print("[OK] Preview saved to %s" % preview_path)
