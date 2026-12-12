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
# Then the Flux (Mk7): white, with a glowing stripe along the pipe on each quarter turn as well.
TIER_COLOURS = [(40, 215, 255), (255, 170, 30), (255, 50, 200), (70, 255, 90), (255, 60, 45), (150, 90, 255), (235, 240, 255)]
FLUX_STRIPE_V = (420, 440)  # px of 1024, mid-way round each quarter turn, on the painted shell
ACCENT = (235, 240, 255)  # junction and pump, which serve every tier: white, as the Flux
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


def accent(albedo, reflection, mask, stem, tint=None, solid=None, glow=True):
    """Writes stem_BC.png and stem_Refl.png: the masked pixels in the accent colour, unpainted, glowing; tinted pixels
    keep their metal shading under the accent colour, without glow; solid pixels are painted the accent colour, without glow."""
    mask = mask.astype(np.float32)
    bc, refl = albedo.copy(), reflection.copy()
    if solid is not None:
        grain = albedo[..., :3].mean(-1, keepdims=True)
        grain = 0.8 + 0.2 * grain / max(grain[solid].mean(), 1)
        p = solid.astype(np.float32)[..., None]
        bc[..., :3] = bc[..., :3] * (1 - p) + np.clip(np.array(ACCENT, np.float32) * 0.75 * grain, 0, 255) * p
        bc[..., 3] = np.maximum(bc[..., 3], 255 * p[..., 0])
        refl[..., 0] *= 1 - 0.8 * p[..., 0]
    if tint is not None:
        t = tint.astype(np.float32)[..., None]
        bc[..., :3] = bc[..., :3] * (1 - t) + bc[..., :3] * np.array(ACCENT, np.float32) / 255 * 1.2 * t
    bc[..., :3] = bc[..., :3] * (1 - mask[..., None]) + np.array(ACCENT, np.float32) * mask[..., None]
    bc[..., 3] = np.maximum(bc[..., 3], 255 * mask)  # bare metal, so paint leaves it alone
    refl[..., 0] *= 1 - mask
    if glow:  # the factory material reads reflection B as glow; the pump's material may read it as something else
        refl[..., 2] = 255 * mask
    bc = np.clip(bc, 0, 255)  # the tint lifts bright bolt heads past 255
    Image.fromarray(bc.astype(np.uint8), "RGBA").save(str(stem) + "_BC.png")
    Image.fromarray(refl.astype(np.uint8), "RGBA").save(str(stem) + "_Refl.png")


def painted_mark(mesh_name, shape, cx, ax, ay, line, min_z, cy=0.0):
    """The Hyperpipes mark (an outlined diamond around a solid one) painted where it lands on a model's top, so it takes
    the texture's shading and filtering like the game's own markings; (x, y) in the model's own cm. Faces pointing up
    and above min_z only. The pump's must be painted (its housing moves as it works, and a separate mesh would be left
    behind)."""
    import importlib.util
    spec = importlib.util.spec_from_file_location("make_lights", Path(__file__).with_name("make-lights.py"))
    lights = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(lights)
    positions, normals, uvs, tris = lights.read_glb(lights.find(mesh_name), 0)

    def inside(x, y):
        dx, dy = np.abs(x - cx), np.abs(y - cy)
        outer = dx / ax + dy / ay <= 1
        hole = dx / (ax - line) + dy / (ay * (1 - line / ax)) < 1
        core = dx / (ax * 0.35) + dy / (ay * 0.35) <= 1
        return (outer & ~hole) | core

    h, w = shape
    mask = np.zeros(shape, bool)
    for tri in tris:
        if sum(normals[i][2] for i in tri) < 0.9 or sum(positions[i][2] for i in tri) < 3 * min_z:
            continue  # the top only: faces whose middle faces up (within about 70 degrees, as the T's top curves into its branch) and sits above min_z
        (u0, v0), (u1, v1), (u2, v2) = ((uvs[i][0] * w, uvs[i][1] * h) for i in tri)
        c0, r0 = int(max(min(u0, u1, u2), 0)), int(max(min(v0, v1, v2), 0))
        c1, r1 = int(min(max(u0, u1, u2), w - 1)) + 1, int(min(max(v0, v1, v2), h - 1)) + 1
        if c1 <= c0 or r1 <= r0:
            continue
        py, px = np.mgrid[r0:r1, c0:c1] + 0.5
        d = (v1 - v2) * (u0 - u2) + (u2 - u1) * (v0 - v2)
        if abs(d) < 1e-9:
            continue
        a = ((v1 - v2) * (px - u2) + (u2 - u1) * (py - v2)) / d
        b = ((v2 - v0) * (px - u2) + (u0 - u2) * (py - v2)) / d
        in_tri = (a >= 0) & (b >= 0) & (a + b <= 1)
        (x0, y0, _), (x1, y1, _), (x2, y2, _) = (positions[i] for i in tri)
        x = a * x0 + b * x1 + (1 - a - b) * x2
        y = a * y0 + b * y1 + (1 - a - b) * y2
        mask[r0:r1, c0:c1] |= in_tri & inside(x, y)
    return mask


def pump_diamond(shape):
    return painted_mark("SM_PipePumpMk2_01", shape, cx=-75.0, ax=56.0, ay=30.0, line=10.0, min_z=95)


def soften(mask, passes=2):
    """A smidge of blur on a mark's edge (two 3x3 box passes, about 1.5 px), so it sits in the texture like its own
    painted markings rather than a hard decal."""
    m = mask.astype(np.float32)
    for _ in range(passes):
        p = np.pad(m, 1, mode="edge")
        m = sum(p[dy:dy + m.shape[0], dx:dx + m.shape[1]] for dy in range(3) for dx in range(3)) / 9
    return m


def main(out=out):
    albedo, reflection = vanilla("TX_PipeMK2_01_Albedo"), vanilla("TX_PipeMK2_01_Reflection")
    if albedo.shape[:2] != (1024, 1024):
        raise SystemExit("TX_PipeMK2_01_Albedo is %s, expected 1024x1024: re-probe RING_U and QUARTER_V" % (albedo.shape[:2],))
    ring = ring_mask(albedo[..., 3])[..., None]
    detail = albedo[..., :3].mean(-1, keepdims=True)
    detail = 0.75 + 0.25 * detail / max(detail[ring[..., 0] > 0].mean(), 1)  # keep the metal's grain, faintly
    out.mkdir(parents=True, exist_ok=True)
    for tier, colour in enumerate(TIER_COLOURS, 1):
        lit = ring.copy()  # glowing, in the tier colour
        if tier == len(TIER_COLOURS):
            lit[FLUX_STRIPE_V[0]:FLUX_STRIPE_V[1], :] = 1
        bc, refl = albedo.copy(), reflection.copy()
        bc[..., :3] = bc[..., :3] * (1 - lit) + np.clip(np.array(colour, np.float32) * detail, 0, 255) * lit
        bc[..., 3] = np.maximum(bc[..., 3], 255 * lit[..., 0])  # bare metal, so paint leaves it alone
        # The latch plates: a darker shade of the tier colour, painted-looking rather than bare metal.
        plate = ((albedo[..., 3] > 200) & (lit[..., 0] == 0)).astype(np.float32)
        plate[QUARTER_V:] = 0
        shade = np.clip(np.array(colour, np.float32) * 0.55 * detail, 0, 255)
        bc[..., :3] = bc[..., :3] * (1 - plate[..., None]) + shade * plate[..., None]
        refl[..., 0] *= (1 - 0.7 * plate) * (1 - lit[..., 0])                 # plates half metal, lit parts none
        refl[..., 1] = refl[..., 1] * (1 - lit[..., 0]) + 90 * lit[..., 0]     # lit parts fairly smooth
        refl[..., 2] = 255 * lit[..., 0]                                       # glow
        Image.fromarray(bc.astype(np.uint8), "RGBA").save(out / ("T_Hyperpipe_BC_Mk%d.png" % tier))
        Image.fromarray(refl.astype(np.uint8), "RGBA").save(out / ("T_Hyperpipe_Refl_Mk%d.png" % tier))
    # The junction: the black gasket ring on each flange glows in the accent colour, and its flange bolts take it as a tint.
    albedo, reflection = vanilla("TX_PipeJunction_01_Albedo"), vanilla("TX_PipeJunction_01_Reflection")
    gasket = albedo[..., :3].mean(-1) < 60
    bolts = np.zeros(gasket.shape, bool)  # the bare-metal bolt heads, tinted blue-grey in the game's texture
    bolts[0:100, 580:960] = True
    bolts &= albedo[..., 2] - albedo[..., 0] > 6
    accent(albedo, reflection, gasket, out / "T_Hyperjunction", tint=bolts)  # no mark: the glowing rings are the look
    # The T junction: its own texture, the same black gasket ring on each flange.
    albedo, reflection = vanilla("TX_PipeJunction_T_BC"), vanilla("TX_PipeJunction_T_Refl")
    gasket = albedo[..., :3].mean(-1) < 60
    accent(albedo, reflection, gasket, out / "T_HyperjunctionT")
    # The T is painted where its AOMask's green is (not by albedo alpha, as the cross). Ours is the game's, unchanged: a
    # place to clear the paint if a mark ever goes on (a mark on the branch also lands on the main pipe: shared UVs).
    ao = vanilla("TX_PipeJunction_T_AOMask")
    Image.fromarray(ao.astype(np.uint8), "RGBA").save(out / "T_HyperjunctionT_AOMasks.png")
    # The pump: the two flange rings and the hazard stripes.
    albedo, reflection = vanilla("TX_PipePumpMk2_BC"), vanilla("TX_PipePumpMk2_Refl")
    if albedo.shape[:2] != (2048, 2048):
        raise SystemExit("TX_PipePumpMk2_BC is %s, expected 2048x2048: re-probe the pump marks" % (albedo.shape[:2],))
    dark = albedo[..., :3].mean(-1) < 60
    y, x = np.mgrid[:2048, :2048]
    rings = np.zeros(dark.shape, bool)
    edges = np.zeros(dark.shape, bool)  # each ring's inner edge, the only part that glows
    for cx in (592, 1020):
        r = np.hypot(x - cx, y - 1340)
        rings |= (r > 85) & (r < 170)
        edges |= (r > 85) & (r < 100)
    stripes = np.zeros(dark.shape, bool)
    stripes[30:110, 1240:1440] = stripes[720:790, 850:1050] = True  # the long band (890:1090) wraps the end fins: left as the game has it
    diamond = pump_diamond(albedo.shape[:2])
    accent(albedo, reflection, np.maximum(dark & edges, soften(diamond)), out / "T_Hyperpump", solid=dark & (rings | stripes) & ~edges & ~diamond, glow=False)
    # The valve (both of ours): its red handwheel and yellow hazard stripes in the accent colour, the only strong colours
    # in its texture; the stripes' black stays. Its glow is all in the added light bands.
    albedo, reflection = vanilla("TX_PipeValve_01_BC"), vanilla("TX_SM_PipeValve_01_MREO")
    coloured = albedo[..., 0] - albedo[..., 2] > 50
    accent(albedo, reflection, np.zeros(coloured.shape), out / "T_Hypervalve", solid=coloured)
    # Its gauge, for the icon render only: the game draws the dial in its shader from this channel mask (R the pale face,
    # G the needle), which Blender can't.
    dial = vanilla("TX_ValveGauge_01") / 255
    face = 130 + 100 * dial[..., :1] * np.ones(3)
    needle = (dial[..., 1:2] > 0.1) * 1.0
    face = face * (1 - needle) + np.array((200, 40, 30)) * needle
    Image.fromarray(face.astype(np.uint8), "RGB").save(out / "GaugePreview_BC.png")
    Image.new("RGB", (4, 4), (0, 120, 0)).save(out / "GaugePreview_Refl.png")
    # The added lights on the junction and pump (scripts/make-lights.py): U 0..0.25 glows in the accent colour,
    # 0.25..0.5 is the dark metal bezel. For the game's factory material: albedo (alpha 255 = unpainted), and
    # reflection R metallic, G roughness, B glow.
    u = np.arange(16)[None, :, None].repeat(16, 0) / 16
    lit = (u < 0.25).astype(np.float32)
    bc = np.concatenate([lit * np.array(ACCENT, np.float32) + (1 - lit) * np.array((24, 25, 28), np.float32), np.full_like(lit, 255)], -1)
    refl = np.concatenate([(1 - lit) * 255, lit * 128 + (1 - lit) * 120, lit * 255, np.full_like(lit, 255)], -1)
    Image.fromarray(bc.astype(np.uint8), "RGBA").save(out / "T_Hyperlights_BC.png")
    Image.fromarray(refl.astype(np.uint8), "RGBA").save(out / "T_Hyperlights_Refl.png")
    # AOMasks: full AO, no primary or secondary paint, so colour swatches leave the lights alone; and a flat normal map.
    Image.new("RGBA", (16, 16), (255, 0, 0, 255)).save(out / "T_Hyperlights_AOMasks.png")
    Image.new("RGBA", (16, 16), (128, 128, 255, 255)).save(out / "T_Hyperlights_N.png")
    print("Hyperpipe textures written to", out)


if __name__ == "__main__":
    import sys
    main(out=Path(sys.argv[sys.argv.index("--out") + 1]) if "--out" in sys.argv else out)
