"""Writes each Hyperpipe tier's textures from the game's Mk.2 pipe ones: the seam ring round the pipe, once a metre,
becomes a band in the tier's colour, unpainted, with its glow mask set, and the latch plates on it a darker shade.

Input: vanilla/ (docs/models.md), searched by file name. Output: assets/derived/T_Hyperpipe_{BC,Refl}_MkN.png.
Run: uv run --with numpy --with pillow python scripts/make-textures.py

Texture layout (probed from SM_Pipe.glb): U runs along the pipe, one repeat a metre; V runs round it, 0..0.84 a quarter
turn (four repeats a turn), the rest is the end caps. Albedo alpha is the paint mask (64 painted shell, 255 bare metal).
Reflection: R metallic, G roughness, B unused by the game, so it carries our glow mask.
"""
from pathlib import Path

import numpy as np
from PIL import Image

root = Path(__file__).resolve().parents[1]
out = root / "assets" / "derived"
# Hyperbelt's tier colours (sRGB): Mk.1 cyan, Mk.2 amber, Mk.3 magenta, Mk.4 green, Mk.5 red, Mk.6 violet.
TIER_COLOURS = [(40, 215, 255), (255, 170, 30), (255, 50, 200), (70, 255, 90), (255, 60, 45), (150, 90, 255)]
RING_U = (494, 531)  # the seam bar, px of 1024
QUARTER_V = 860      # px of 1024: V 0.84, where the quarter-turn tile ends and the end caps start


def vanilla(name):
    found = sorted((root / "vanilla").rglob(name + ".png"))
    if not found:
        raise SystemExit("Missing vanilla/%s.png (export it as docs/models.md says)" % name)
    return np.asarray(Image.open(found[0]).convert("RGBA")).astype(np.float32)


def ring_mask(alpha):
    """1 on the seam ring, on bare metal only, across the whole quarter-turn tile (so it runs over the latches too)."""
    mask = np.zeros(alpha.shape, np.float32)
    mask[:QUARTER_V, RING_U[0]:RING_U[1]] = 1
    return mask * (alpha > 200)


def main(out=out):
    albedo, reflection = vanilla("TX_PipeMK2_01_Albedo"), vanilla("TX_PipeMK2_01_Reflection")
    if albedo.shape[:2] != (1024, 1024):
        raise SystemExit("TX_PipeMK2_01_Albedo is %s, expected 1024x1024: re-probe RING_U and QUARTER_V" % (albedo.shape[:2],))
    ring = ring_mask(albedo[..., 3])[..., None]
    detail = albedo[..., :3].mean(-1, keepdims=True)
    detail = 0.75 + 0.25 * detail / max(detail[ring[..., 0] > 0].mean(), 1)  # keep the metal's grain, faintly
    out.mkdir(parents=True, exist_ok=True)
    for tier, colour in enumerate(TIER_COLOURS, 1):
        bc = albedo.copy()
        bc[..., :3] = bc[..., :3] * (1 - ring) + np.clip(np.array(colour, np.float32) * detail, 0, 255) * ring
        refl = reflection.copy()
        # The latch plates: a darker shade of the tier colour, painted-looking rather than bare metal.
        plate = ((albedo[..., 3] > 200) & (ring[..., 0] == 0)).astype(np.float32)
        plate[QUARTER_V:] = 0
        shade = np.clip(np.array(colour, np.float32) * 0.55 * detail, 0, 255)
        bc[..., :3] = bc[..., :3] * (1 - plate[..., None]) + shade * plate[..., None]
        refl[..., 0] *= 1 - 0.7 * plate
        refl[..., 0] = refl[..., 0] * (1 - ring[..., 0])                       # not metallic
        refl[..., 1] = refl[..., 1] * (1 - ring[..., 0]) + 90 * ring[..., 0]   # fairly smooth
        refl[..., 2] = 255 * ring[..., 0]                                      # glow
        Image.fromarray(bc.astype(np.uint8), "RGBA").save(out / ("T_Hyperpipe_BC_Mk%d.png" % tier))
        Image.fromarray(refl.astype(np.uint8), "RGBA").save(out / ("T_Hyperpipe_Refl_Mk%d.png" % tier))
    print("Hyperpipe textures written to", out)


if __name__ == "__main__":
    import sys
    main(out=Path(sys.argv[sys.argv.index("--out") + 1]) if "--out" in sys.argv else out)
