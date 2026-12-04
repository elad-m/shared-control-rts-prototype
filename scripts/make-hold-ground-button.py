"""Builds the Hold Ground command-bar button, SCHoldGround.tga, and the marker shown left of a
holding unit's health bar, SCHoldGroundMarker.tga.

The single-barrel tank of the repair-and-return button (generic, not a model from the game)
with a symbol that says "stays here": a steel anchor dug into the ground in front of it, a
gold padlock, or a red flag planted beside it inside a dashed ring. The marker is the same
symbol alone, with a black outline so it reads on any ground.

    python scripts/make-hold-ground-button.py [--style flag|anchor|lock] [--preview <folder>]

Writes resources/shared-control/Art/Textures/SCHoldGround.tga, SCHoldGroundMarker.tga and
preview PNGs beside them. With --preview, also writes a sheet of all three styles to that folder.
"""

import importlib.util
import pathlib
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

from button_paint import H, HS, OUT, S, W, WS, drop_shadow, material, p, save, vignette

HERE = pathlib.Path(__file__).resolve().parent
_spec = importlib.util.spec_from_file_location("run_over_button", HERE / "make-run-over-button.py")
ro = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ro)

ro.PITCH = 0.0                       # standing level on the ground
ro.TURRET_YAW = -12                  # gun forward and a little away
ro.BARRELS = ((0.0, 0.18),)          # one gun

CAM_EYE = (12.0, 13.5, 7.0)
CAM_TARGET = (4.6, 0.0, 1.3)
CAM_ZOOM = 100.0
CAM_CENTER = (26.5, 29.5)

INK = (16, 16, 12, 255)
STEEL = (176, 180, 186)
GOLD = (232, 182, 40)
RED = (214, 40, 30)
YELLOW = (240, 210, 60, 255)

MARKER = 64                          # marker texture size; the symbol fills the middle 48x48
MARKER_COLOR = {"anchor": (225, 228, 235), "lock": GOLD, "flag": RED}


# --- the symbols, drawn as masks centred on (cx, cy), r about half their height (button pixels) ---

def anchor(d, cx, cy, r):
    w = r * 0.16
    d.ellipse([p(cx - r * 0.2, cy - r * 1.0), p(cx + r * 0.2, cy - r * 0.6)], outline=255, width=int(w * S * 0.8))
    d.line([p(cx, cy - r * 0.6), p(cx, cy + r * 0.85)], fill=255, width=int(w * S))
    d.line([p(cx - r * 0.45, cy - r * 0.38), p(cx + r * 0.45, cy - r * 0.38)], fill=255, width=int(w * S))
    d.arc([p(cx - r * 0.8, cy - r * 0.05), p(cx + r * 0.8, cy + r * 0.95)], 15, 165, fill=255, width=int(w * S))
    for sgn in (-1, 1):
        tx, ty = cx + sgn * r * 0.78, cy + r * 0.55
        d.polygon([p(tx - sgn * r * 0.05, ty - r * 0.35), p(tx + sgn * r * 0.2, ty + r * 0.05), p(tx - sgn * r * 0.25, ty + r * 0.1)], fill=255)


def lock(d, cx, cy, r):
    d.arc([p(cx - r * 0.5, cy - r * 1.05), p(cx + r * 0.5, cy + r * 0.05)], 180, 360, fill=255, width=int(r * 0.2 * S))
    for sgn in (-1, 1):
        d.line([p(cx + sgn * r * 0.45, cy - r * 0.5), p(cx + sgn * r * 0.45, cy - r * 0.1)], fill=255, width=int(r * 0.2 * S))
    d.rounded_rectangle([p(cx - r * 0.75, cy - r * 0.15), p(cx + r * 0.75, cy + r * 0.95)], radius=int(r * 0.15 * S), fill=255)
    d.ellipse([p(cx - r * 0.14, cy + r * 0.2), p(cx + r * 0.14, cy + r * 0.48)], fill=0)
    d.polygon([p(cx - r * 0.07, cy + r * 0.4), p(cx + r * 0.07, cy + r * 0.4), p(cx + r * 0.12, cy + r * 0.75), p(cx - r * 0.12, cy + r * 0.75)], fill=0)


def flag(d, cx, cy, r):
    d.line([p(cx - r * 0.45, cy - r * 1.0), p(cx - r * 0.45, cy + r * 1.0)], fill=255, width=int(r * 0.16 * S))
    d.polygon([p(cx - r * 0.4, cy - r * 1.0), p(cx + r * 0.75, cy - r * 0.7), p(cx + r * 0.55, cy - r * 0.45),
               p(cx + r * 0.8, cy - r * 0.15), p(cx - r * 0.4, cy - r * 0.25)], fill=255)


SYMBOLS = {"anchor": anchor, "lock": lock, "flag": flag}


def symbol_mask(style, cx, cy, r):
    m = Image.new("L", (WS, HS), 0)
    SYMBOLS[style](ImageDraw.Draw(m), cx, cy, r)
    return m


def stamp(img, mask, color, seed):
    """Paints a symbol over the scene with a dark halo and a shadow."""
    layer = material(mask, color, seed, grime=0.08, chips=0.05, edge=1.3, outline=1.4)
    halo = Image.new("RGBA", (WS, HS), (0, 0, 0, 0))
    halo.paste(INK, (0, 0), mask.filter(ImageFilter.MaxFilter(9)))
    drop_shadow(img, layer, 0.8 * S, 1.3 * S, S * 0.7, alpha=170)
    img.alpha_composite(halo)
    img.alpha_composite(layer)


# --- the button ---

def scene(style):
    cam = ro.Camera(eye=CAM_EYE, target=CAM_TARGET, zoom=CAM_ZOOM, center=CAM_CENTER)
    img = ro.ground()
    sh = Image.new("RGBA", (WS, HS), (0, 0, 0, 0))
    foot = [(-0.6, -2.2, 0), (8.6, -2.2, 0), (8.6, 2.3, 0), (-0.6, 2.3, 0)]
    ImageDraw.Draw(sh).polygon([p(*cam.project(q)) for q in foot], fill=(36, 26, 14, 170))
    img.alpha_composite(sh.filter(ImageFilter.GaussianBlur(S * 1.2)))
    if style == "flag":
        # a dashed ring of stakes on the ground round the tank: its patch of ground
        ring = Image.new("RGBA", (WS, HS), (0, 0, 0, 0))
        rd = ImageDraw.Draw(ring)
        for k in range(18):
            for grow, col in ((1.2, INK), (0.0, YELLOW)):
                rd.arc([p(4 - grow / 2, 22 - grow / 2), p(56 + grow / 2, 46 + grow / 2)], k * 20, k * 20 + 11,
                       fill=col, width=int((1.6 + grow) * S))
        back = ring.copy()
        ImageDraw.Draw(back).rectangle([0, int(34 * S), WS, HS], fill=(0, 0, 0, 0))
        img.alpha_composite(back)                       # far half of the ring behind the tank
    tank = Image.new("RGBA", (WS, HS), (0, 0, 0, 0))
    ro.tank(tank, cam)
    img.alpha_composite(tank)
    if style == "flag":
        front = ring.copy()
        ImageDraw.Draw(front).rectangle([0, 0, WS, int(34 * S)], fill=(0, 0, 0, 0))
        img.alpha_composite(front)
        stamp(img, symbol_mask("flag", 47.0, 21.0, 12.0), RED, 903)
    elif style == "lock":
        stamp(img, symbol_mask("lock", 44.0, 24.0, 12.0), GOLD, 902)
    else:
        stamp(img, symbol_mask("anchor", 46.5, 33.0, 11.0), STEEL, 901)
    return vignette(img)


# --- the marker ---

def marker(style):
    big = symbol_mask(style, W / 2, H / 2, 20)
    glyph = big.crop(big.getbbox())
    side = max(glyph.size)
    square = Image.new("L", (side, side), 0)
    square.paste(glyph, ((side - glyph.width) // 2, (side - glyph.height) // 2))
    inner = MARKER - 16 - 8                 # leave room for the outline inside the middle 48x48
    m = Image.new("L", (MARKER, MARKER), 0)
    m.paste(square.resize((inner, inner), Image.LANCZOS), (12, 12))
    out = Image.new("RGBA", (MARKER, MARKER), (0, 0, 0, 0))
    out.paste((0, 0, 0, 255), (0, 0), m.filter(ImageFilter.MaxFilter(7)))
    out.paste(MARKER_COLOR[style] + (255,), (0, 0), m)
    return out


def save_marker(img, root):
    target = root / "resources" / "shared-control" / "Art" / "Textures" / "SCHoldGroundMarker.tga"
    img.save(target)
    img.save(target.with_name("SCHoldGroundMarker-preview.png"))
    print("Wrote", target)


def preview(out):
    try:
        font = ImageFont.truetype("segoeuib.ttf", 26)
        small = ImageFont.truetype("segoeui.ttf", 18)
    except OSError:
        font = small = ImageFont.load_default()
    bw, bh = W * OUT, H * OUT
    rowh = bh + 70
    page = Image.new("RGBA", (bw + W * 2 + 300, 40 + rowh * len(SYMBOLS)), (24, 28, 22, 255))
    d = ImageDraw.Draw(page)
    for n, style in enumerate(SYMBOLS):
        y = 20 + n * rowh
        d.text((30, y), style, fill=(237, 242, 233), font=font)
        img = scene(style)
        page.alpha_composite(img.resize((bw, bh), Image.LANCZOS), (30, y + 36))
        page.alpha_composite(img.resize((W * 2, H * 2), Image.LANCZOS), (60 + bw, y + 36))
        page.alpha_composite(marker(style).resize((96, 96), Image.LANCZOS), (90 + bw + W * 2, y + 36))
        page.alpha_composite(marker(style).crop((8, 8, 56, 56)).resize((12, 12), Image.LANCZOS), (200 + bw + W * 2, y + 36))
        d.text((90 + bw + W * 2, y + 140), "marker, big and in game", fill=(171, 183, 166), font=small)
    page.save(out / "hold-ground-styles.png")
    print("Wrote", out / "hold-ground-styles.png")


def main():
    args = sys.argv[1:]
    style = "flag"
    if "--style" in args:
        style = args[args.index("--style") + 1]
    if style not in SYMBOLS:
        raise SystemExit("unknown style " + style)
    save(scene(style), HERE.parent, "SCHoldGround")
    save_marker(marker(style), HERE.parent)
    if "--preview" in args:
        out = pathlib.Path(args[args.index("--preview") + 1])
        out.mkdir(parents=True, exist_ok=True)
        preview(out)


if __name__ == "__main__":
    main()
