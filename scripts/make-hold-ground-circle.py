"""Builds the Hold Ground range circle, SCHoldGroundRadius.tga: what follows the cursor while the
player picks the spot to hold.

A white ring on the unit's weapon range, a faint white fill for the ground it covers, and four
small red flags on the ring, the flag of the Hold Ground button. Drawn as light as the game's own
guard circle. The game lays it flat on the ground, sized so the ring is on the range, and pulses it
the way it pulses the guard circle.

    python scripts/make-hold-ground-circle.py

Writes resources/shared-control/Art/Textures/SCHoldGroundRadius.tga and a preview PNG beside it.
"""

import math
import pathlib

from PIL import Image, ImageDraw

HERE = pathlib.Path(__file__).resolve().parent
TARGET = HERE.parent / "resources" / "shared-control" / "Art" / "Textures" / "SCHoldGroundRadius.tga"

SIZE = 512
RING = 232                 # ring radius in pixels; the game scales the picture so the ring lands on the range
SS = 4                     # drawn this much larger, then scaled down, for smooth edges
# Like the game's own guard circle (SCCGuard_Generic): a white line at about 70% with a soft glow, no
# dark edge; the game pulses it between half and full of that, as it does the guard circle.
LINE = 180                 # alpha of the ring and the flag poles
GLOW = 54                  # alpha of the glow right next to the ring, fading out over GLOW_WIDTH
GLOW_WIDTH = 22
FILL = 12                  # alpha of the faint fill over the ground it covers
RED = (214, 40, 30)


def ring(d, c, r, width, alpha):
    d.ellipse([c - r, c - r, c + r, c + r], outline=(255, 255, 255, alpha), width=width)


def draw():
    n = SIZE * SS
    c = n / 2
    r = RING * SS
    im = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.ellipse([c - r, c - r, c + r, c + r], fill=(255, 255, 255, FILL))
    glow = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    for k in range(GLOW_WIDTH, 0, -1):     # outside in, each band a little stronger
        alpha = int(GLOW * (1 - k / (GLOW_WIDTH + 1)) ** 1.6)
        for sign in (1, -1):
            rr = r + sign * (3 + k) * SS
            gd.ellipse([c - rr, c - rr, c + rr, c + rr], outline=(255, 255, 255, alpha), width=SS + 1)
    im.alpha_composite(glow)
    ring(d, c, r + 3 * SS, 6 * SS, LINE)
    # Flags stand up the picture (north up), on the ring's diagonals.
    s = 30 * SS
    for k in range(4):
        a = math.pi / 4 + k * math.pi / 2
        x, y = c + r * math.cos(a), c + r * math.sin(a)
        top = y - s * 1.25
        d.line([(x, y + s * 0.15), (x, top)], fill=(255, 255, 255, LINE), width=4 * SS)
        d.polygon([(x + 2 * SS, top), (x + s * 0.95, top + s * 0.3), (x + 2 * SS, top + s * 0.6)], fill=RED + (200,))
    return im.resize((SIZE, SIZE), Image.LANCZOS)


def main():
    im = draw()
    TARGET.parent.mkdir(parents=True, exist_ok=True)
    im.save(TARGET)
    preview = Image.new("RGBA", im.size, (92, 98, 62, 255))
    preview.alpha_composite(im)
    preview.save(TARGET.with_name("SCHoldGroundRadius-preview.png"))
    print("Wrote", TARGET)


if __name__ == "__main__":
    main()
