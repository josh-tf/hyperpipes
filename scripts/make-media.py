"""Transparent renders of the pipes, Hyperjunction and Hyperpump for the banner and logo (docs/media), cropped to their
edges; scripts/make-banner.mjs composes them. Run scripts/make-textures.py and scripts/make-lights.py first, then:
    uv run --with pillow python scripts/make-media.py"""
import subprocess
from pathlib import Path

from PIL import Image

root = Path(__file__).resolve().parent.parent
media = root / "docs/media"
subprocess.run(["blender", "-b", "--factory-startup", "--python", str(root / "scripts/render-preview.py"), "--", str(media), "--media"],
               check=True, stdout=subprocess.DEVNULL)
for png in media.glob("render-*.png"):
    im = Image.open(png)
    im.crop(im.getbbox()).save(png)
# The buffers' game material can't be rendered here; their game icons show the same models.
for out, game in (("render-buffer.png", "IconDesc_FluidStorage_512.png"), ("render-buffer-industrial.png", "FluidStorageIndustrial_512.png")):
    im = Image.open(sorted((root / "vanilla").rglob(game))[0]).convert("RGBA")
    im.crop(im.getbbox()).save(media / out)
print("renders written to", media)
