"""
Generate multiple dithered versions of an image for a 128x32 OLED comparison.
Outputs preview PNGs so user can compare quality.
"""

from PIL import Image, ImageEnhance, ImageFilter, ImageOps
import sys, os, struct

W, H = 128, 32
INPUT = sys.argv[1]
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "previews")
os.makedirs(OUT_DIR, exist_ok=True)

def load_and_crop(img, crop_mode="full"):
    """Load, crop, and resize to 128x32."""
    if crop_mode == "face":
        # Crop upper 60% of image (focus on face/upper body)
        w, h = img.size
        img = img.crop((0, 0, w, int(h * 0.45)))
    elif crop_mode == "face_tight":
        # Crop to roughly center-upper area (tighter face crop)
        w, h = img.size
        img = img.crop((int(w * 0.15), 0, int(w * 0.85), int(h * 0.42)))

    # Cover-fit to 128x32
    src_w, src_h = img.size
    scale = max(W / src_w, H / src_h)
    new_w, new_h = int(src_w * scale), int(src_h * scale)
    img = img.resize((new_w, new_h), Image.LANCZOS)
    left = (new_w - W) // 2
    top = (new_h - H) // 2
    return img.crop((left, top, left + W, top + H))

def atkinson_dither(img):
    """Atkinson dithering - used by original Macintosh. Preserves more whites."""
    pixels = list(img.getdata())
    w, h = img.size
    buf = [float(p) for p in pixels]

    for y in range(h):
        for x in range(w):
            i = y * w + x
            old = buf[i]
            new = 255.0 if old >= 128 else 0.0
            buf[i] = new
            err = (old - new) / 8.0  # Atkinson divides by 8, not distributing full error

            # Spread to 6 neighbors (not 4 like F-S)
            neighbors = [
                (x+1, y), (x+2, y),
                (x-1, y+1), (x, y+1), (x+1, y+1),
                (x, y+2)
            ]
            for nx, ny in neighbors:
                if 0 <= nx < w and 0 <= ny < h:
                    buf[ny * w + nx] += err

    result = Image.new("L", (w, h))
    result.putdata([max(0, min(255, int(v))) for v in buf])
    return result.convert("1", dither=Image.Dither.NONE)

def stucki_dither(img):
    """Stucki dithering - wider error diffusion for smoother gradients."""
    pixels = list(img.getdata())
    w, h = img.size
    buf = [float(p) for p in pixels]

    for y in range(h):
        for x in range(w):
            i = y * w + x
            old = buf[i]
            new = 255.0 if old >= 128 else 0.0
            buf[i] = new
            err = old - new

            diffusion = [
                (x+1, y, 8/42), (x+2, y, 4/42),
                (x-2, y+1, 2/42), (x-1, y+1, 4/42), (x, y+1, 8/42), (x+1, y+1, 4/42), (x+2, y+1, 2/42),
                (x-2, y+2, 1/42), (x-1, y+2, 2/42), (x, y+2, 4/42), (x+1, y+2, 2/42), (x+2, y+2, 1/42),
            ]
            for nx, ny, coeff in diffusion:
                if 0 <= nx < w and 0 <= ny < h:
                    buf[ny * w + nx] += err * coeff

    result = Image.new("L", (w, h))
    result.putdata([max(0, min(255, int(v))) for v in buf])
    return result.convert("1", dither=Image.Dither.NONE)

def preprocess(img, mode="default"):
    """Apply different preprocessing pipelines."""
    if mode == "default":
        img = ImageEnhance.Contrast(img).enhance(1.4)
    elif mode == "enhanced":
        img = ImageOps.equalize(img)  # histogram equalization
        img = ImageEnhance.Contrast(img).enhance(1.3)
        img = img.filter(ImageFilter.SHARPEN)
    elif mode == "bright":
        img = ImageOps.autocontrast(img, cutoff=2)
        img = ImageEnhance.Brightness(img).enhance(1.3)
        img = ImageEnhance.Contrast(img).enhance(1.5)
        img = img.filter(ImageFilter.SHARPEN)
    elif mode == "sharp_eq":
        img = ImageOps.equalize(img)
        img = img.filter(ImageFilter.UnsharpMask(radius=2, percent=150, threshold=3))
        img = ImageEnhance.Contrast(img).enhance(1.2)
    return img

# --- Generate all variants ---
original = Image.open(INPUT).convert("L")

variants = [
    # (name, crop_mode, preprocess_mode, dither_func_name)
    ("1_current_floyd_steinberg",   "full",       "default",   "floyd"),
    ("2_enhanced_floyd_steinberg",  "full",       "enhanced",  "floyd"),
    ("3_atkinson_enhanced",         "full",       "enhanced",  "atkinson"),
    ("4_stucki_enhanced",           "full",       "enhanced",  "stucki"),
    ("5_face_crop_floyd",           "face",       "enhanced",  "floyd"),
    ("6_face_crop_atkinson",        "face",       "enhanced",  "atkinson"),
    ("7_tight_face_floyd",          "face_tight", "sharp_eq",  "floyd"),
    ("8_tight_face_atkinson",       "face_tight", "sharp_eq",  "atkinson"),
    ("9_bright_full_atkinson",      "full",       "bright",    "atkinson"),
]

for name, crop, preproc, dither in variants:
    img = load_and_crop(original.copy(), crop)
    img = preprocess(img, preproc)

    if dither == "floyd":
        result = img.convert("1")  # PIL default Floyd-Steinberg
    elif dither == "atkinson":
        result = atkinson_dither(img)
    elif dither == "stucki":
        result = stucki_dither(img)

    # Save 4x scaled preview for easier viewing
    preview = result.resize((W * 4, H * 4), Image.NEAREST)
    preview.save(os.path.join(OUT_DIR, f"{name}.png"))
    print(f"[OK] {name}.png")

print(f"\nAll previews saved to: {OUT_DIR}")
print("Compare them and tell me which one you like best!")
