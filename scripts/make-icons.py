"""Build menu, research and MAM icons (assets/icons, committed) and the mod icon (Hyperpipes/Resources/Icon128.png).
Renders each part in Blender (scripts/render-preview.py --icons), then crops it and centres it on a 256 px square.
Run scripts/make-textures.py and scripts/make-lights.py first, then:
    uv run --with pillow python scripts/make-icons.py"""
import subprocess
import tempfile
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

root = Path(__file__).resolve().parent.parent
icons = root / "assets/icons"
icons.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory() as tmp:
    subprocess.run(["blender", "-b", "--factory-startup", "--python", str(root / "scripts/render-preview.py"), "--", tmp, "--icons"],
                   check=True, stdout=subprocess.DEVNULL)
    for png in sorted(Path(tmp).glob("Icon_*.png")):
        im = Image.open(png)
        # A soft bloom round the white lights, which Blender's render leaves out: near-white pixels, blurred and added.
        lum = im.convert("L").point(lambda v: 255 if v > 225 else 0)
        halo = Image.composite(im, Image.new("RGBA", im.size), lum).filter(ImageFilter.GaussianBlur(6))
        im = Image.alpha_composite(im, ImageChops.multiply(halo, Image.new("RGBA", im.size, (255, 255, 255, 150))))
        im = im.crop(im.getbbox())
        im.thumbnail((236, 236), Image.LANCZOS)  # 10 px margin, as the game's icons
        square = Image.new("RGBA", (256, 256))
        square.paste(im, ((256 - im.width) // 2, (256 - im.height) // 2))
        square.save(icons / png.name)
        print(png.name)
# The buffers keep the game's look (their material is a texture array, not retextured), so their icons are the game's
# with the Hyperpipes mark, an outlined diamond round a solid one, in white on a dark disc.
for name, game in (("Hyperbuffer", "IconDesc_FluidStorage_512"), ("HyperbufferIndustrial", "FluidStorageIndustrial_512")):
    found = sorted((root / "vanilla").rglob(game + ".png"))
    if not found:
        raise SystemExit("Missing vanilla/%s.png (export it as docs/models.md says)" % game)
    big = Image.open(found[0]).convert("RGBA").resize((1024, 1024), Image.LANCZOS)  # drawn at 4x, then scaled down smooth
    d = ImageDraw.Draw(big)
    cx, cy, r = 800, 800, 190
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(28, 30, 34, 255), outline=(235, 240, 255, 255), width=14)
    diamond = lambda a: [(cx, cy - a), (cx + a, cy), (cx, cy + a), (cx - a, cy)]
    d.polygon(diamond(130), outline=(235, 240, 255, 255), width=26)
    d.polygon(diamond(48), fill=(235, 240, 255, 255))
    big.resize((256, 256), Image.LANCZOS).save(icons / ("Icon_%s.png" % name))
    print("Icon_%s.png" % name)
resources = root / "Hyperpipes/Resources"
resources.mkdir(exist_ok=True)


def flat_icon(size=128, ss=8):
    """The mod icon, in our mods' pause-menu style (flat white on transparent): Hyperbelt's gauge, needle at max, over a
    pipe with flanged ends and a seam ring between, where Hyperbelt has its belt."""
    import math
    S = size * ss
    im = Image.new("L", (S, S))
    d = ImageDraw.Draw(im)
    P = lambda x, y: (x * S, y * S)
    cx, cy = .5, .56
    at = lambda r, a: P(cx + r * math.cos(math.radians(a)), cy - r * math.sin(math.radians(a)))

    def arc(r0, r1, a0, a1, n=48):
        angles = [a0 + (a1 - a0) * i / n for i in range(n + 1)]
        d.polygon([at(r1, a) for a in angles] + [at(r0, a) for a in reversed(angles)], fill=255)
    arc(.33, .40, 180, 48)                                                     # dial
    arc(.29, .44, 40, 0)                                                       # its top zone
    for a in (180, 147, 114, 81):
        arc(.25, .31, a - 2.2, a + 2.2, 4)                                     # ticks
    d.polygon([at(.035, 104), at(.31, 14), at(.035, -76), at(.056, 194)], fill=255)  # needle at max
    d.ellipse([*P(cx - .06, cy - .06), *P(cx + .06, cy + .06)], fill=255)      # hub
    d.rectangle([*P(.14, .72), *P(.86, .86)], fill=255)                        # the pipe
    for x in (.06, .80):
        d.rectangle([*P(x, .68), *P(x + .14, .90)], fill=255)                  # its flanges
    d.rectangle([*P(.47, .72), *P(.53, .86)], fill=0)                          # a seam ring, cut out
    out = Image.new("RGBA", (S, S), (255, 255, 255, 0))
    out.putalpha(im)
    return out.resize((size, size), Image.LANCZOS)


def hyper_tab_icon(size=128, ss=8):
    """The shared Hyper build menu tab: a white italic H with speed lines, solid like the game's own tab icons.
    Hyperbelt and Hyperspawner draw the same one; keep the three copies alike."""
    n = size * ss
    im = Image.new("L", (n, n), 0)
    d = ImageDraw.Draw(im)
    lean, k = 0.22, n * 0.92 / 100  # italic slant; a 0..100 square with 4 units of margin

    def bar(x0, y0, x1, y1):
        def at(x, y):
            return (n * 0.04 + (x + lean * (100 - y) - 12) * k, n * 0.04 + y * k)
        d.polygon([at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)], fill=255)
    bar(34, 10, 52, 90), bar(70, 10, 88, 90), bar(40, 41, 82, 59)  # the H
    for y, length in ((22, 22), (48, 30), (74, 22)):                 # speed lines
        bar(30 - length, y, 26, y + 7)
    out = Image.new("RGBA", (n, n), (245, 245, 245, 0))
    out.putalpha(im)
    return out.resize((size, size), Image.LANCZOS)


flat_icon().save(resources / "Icon128.png")
hyper_tab_icon().save(icons / "Icon_HyperCategory.png")
print("icons written to", icons, "and", resources / "Icon128.png")
