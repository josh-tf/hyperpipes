"""Builds the Hyperjunction and Hyperpump models: the game's junction and Mk.2 pump with glowing light bands added (as
Hyperbelt does for its lifts). Stdlib only.

Input, exported from the game with FModel (docs/models.md) into vanilla/: SM_Pipe_Junction_Cross_01.glb, SM_PipePumpMk2_01.glb.
They are Coffee Stain's models, so the derived meshes in assets/derived/ stay out of git.
Output, in assets/derived/: SM_HyperjunctionLights.obj and SM_HyperpumpLights.obj, the light bands alone (material
"Light"), which the mod attaches to the game's own meshes (Hyperpipes.cpp: those keep their eight UV sets, and the
pump's material animates its pistons through them, so they are not re-imported). SM_Hyperjunction.obj ("Vanilla",
"Light") and SM_Hyperpump.obj ("Vanilla", "Glass", "Light") are the whole models, for scripts/render-preview.py.
The "Light" faces use two U positions of a small texture: LIT glows in the accent colour, BEZEL is dark metal.

Positions are Unreal cm (X forward, Y right, Z up), probed from the real meshes:
  junction: flanges on +-X and +-Y; each flange's rim is a cylinder of radius 100 from 112 to 132 cm out from the centre.
  pump:     the flow runs along X; end faces at X = -220.7 and 278.6 (rim radius 100); end collars of radius 120 at
            X -180..-165 and 210..220 (only partly round, so no lights there).
"""
import json
import math
import struct
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
vanilla, out = root / "vanilla", root / "assets" / "derived"
LIT, BEZEL = 0.125, 0.375  # U of the glowing and dark metal bands in T_Hyperlights_* (scripts/make-textures.py)
SEGMENTS = 64              # per ring
TYPES = {5126: "f", 5125: "I", 5123: "H", 5121: "B"}
SIZES = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def read_glb(path, primitive=0):
    """Positions, normals (both Unreal cm/axes) and uv0 per vertex, and triangles, of one primitive."""
    data = path.read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    gltf, blob = json.loads(data[20:20 + length]), 20 + length + 8

    def accessor(index):
        a = gltf["accessors"][index]
        view = gltf["bufferViews"][a["bufferView"]]
        kind, size = TYPES[a["componentType"]], SIZES[a["type"]]
        width = struct.calcsize(kind) * size
        stride, start = view.get("byteStride") or width, blob + view.get("byteOffset", 0) + a.get("byteOffset", 0)
        return [struct.unpack_from("<%d%s" % (size, kind), data, start + i * stride) for i in range(a["count"])]

    primitive = gltf["meshes"][0]["primitives"][primitive]
    # glTF is metres, Y up; FModel writes Unreal (X, Y, Z) as (X, Z, Y).
    ue = lambda v, scale: (v[0] * scale, v[2] * scale, v[1] * scale)
    positions = [ue(v, 100) for v in accessor(primitive["attributes"]["POSITION"])]
    normals = [ue(v, 1) for v in accessor(primitive["attributes"]["NORMAL"])]
    uvs = accessor(primitive["attributes"]["TEXCOORD_0"])
    flat = [i[0] for i in accessor(primitive["indices"])]
    return positions, normals, uvs, [flat[i:i + 3] for i in range(0, len(flat), 3)]


def band(faces, frame, x0, x1, radius, proud=0.8):
    """A ring standing proud of a cylinder around frame's X axis, from x0 to x1: its outer face glows, its sides are
    bezel. frame(x, y, z) maps the ring's own axes to the model's (the ring's X is along the cylinder's axis)."""
    r0, r1 = radius - 0.5, radius + proud
    for i in range(SEGMENTS):
        a, b = (2 * math.pi * k / SEGMENTS for k in (i, i + 1))
        at = lambda x, r, t: frame(x, r * math.cos(t), r * math.sin(t))
        mid = (a + b) / 2
        outward = frame(0, math.cos(mid), math.sin(mid))
        faces.append(([at(x0, r1, a), at(x1, r1, a), at(x1, r1, b), at(x0, r1, b)], outward, True))
        for x, side in ((x0, -1), (x1, 1)):
            faces.append(([at(x, r0, a), at(x, r1, a), at(x, r1, b), at(x, r0, b)], frame(side, 0, 0), False))


def disc_ring(faces, frame, x, r0, r1, facing):
    """A flat glowing ring in the plane frame-X = x, from radius r0 to r1, facing frame-X * facing."""
    for i in range(SEGMENTS):
        a, b = (2 * math.pi * k / SEGMENTS for k in (i, i + 1))
        at = lambda r, t: frame(x, r * math.cos(t), r * math.sin(t))
        faces.append(([at(r0, a), at(r1, a), at(r1, b), at(r0, b)], frame(facing, 0, 0), True))


def surface(mesh, x, y):
    """The model's highest point above (x, y): where a vertical line there first meets its triangles from above."""
    positions, _, _, tris = mesh
    best = None
    for tri in tris:
        (ax, ay, az), (bx, by, bz), (cx, cy, cz) = (positions[i] for i in tri)
        d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(d) < 1e-9:
            continue
        u = ((by - cy) * (x - cx) + (cx - bx) * (y - cy)) / d
        v = ((cy - ay) * (x - cx) + (ax - cx) * (y - cy)) / d
        if u >= 0 and v >= 0 and u + v <= 1:
            z = u * az + v * bz + (1 - u - v) * cz
            best = z if best is None else max(best, z)
    return best


def draped_diamond(faces, height, cx, cy, ax, ay, line=None, proud=0.8, step=2.0):
    """A glowing diamond centred on (cx, cy), half-lengths ax along X and ay along Y, laid on the surface height(x, y).
    With line, only an outline that wide (measured along X) is drawn."""
    def spans(y):
        outer = ax * (1 - abs(y) / ay)
        if line is None or abs(y) >= ay * (1 - line / ax):
            return [(-outer, outer)]
        inner = outer - line
        return [(-outer, -inner), (inner, outer)]
    lift = lambda x, y: (cx + x, cy + y, height(cx + x, cy + y) + proud)
    n = int(2 * ay / step)
    for i in range(n):
        ya, yb = -ay + i * 2 * ay / n, -ay + (i + 1) * 2 * ay / n
        for (a0, a1), (b0, b1) in zip(spans(ya), spans(yb)):
            points = [lift(a0, ya), lift(a1, ya), lift(b1, yb), lift(b0, yb)]
            points = [q for k, q in enumerate(points) if q != points[k - 1]]  # a tip's corners meet: a triangle
            if len(points) < 3:
                continue
            (px, py, pz), (qx, qy, qz), (rx, ry, rz) = points[0], points[1], points[2]
            g = ((qy - py) * (rz - pz) - (qz - pz) * (ry - py), (qz - pz) * (rx - px) - (qx - px) * (rz - pz),
                 (qx - px) * (ry - py) - (qy - py) * (rx - px))
            length = math.sqrt(sum(c * c for c in g)) or 1
            normal = tuple(c / length for c in g)
            faces.append((points, normal if normal[2] > 0 else tuple(-c for c in normal), True))


def emblem(faces, height, cx, cy, ax, ay, line):
    """The Hyperpipes mark: an outlined diamond around a solid one."""
    draped_diamond(faces, height, cx, cy, ax, ay, line)
    draped_diamond(faces, height, cx, cy, ax * 0.35, ay * 0.35)


def junction_lights(faces, mesh):
    # One band round each flange's rim, mid-way along it; the four flanges are the +X one turned 90 degrees at a time.
    for turn in range(4):
        c, s = round(math.cos(turn * math.pi / 2)), round(math.sin(turn * math.pi / 2))
        frame = lambda x, y, z, c=c, s=s: (x * c - y * s, x * s + y * c, z)
        band(faces, frame, 115, 129, 100, proud=1.5)
    # The mark draped over the top of the centre (flat to radius 30, then curving down), its points towards the flanges.
    emblem(faces, lambda x, y: surface(mesh, x, y), 0, 0, 48, 48, 11)


def pump_lights(faces, mesh):
    # The pump's mark is painted on its top housing instead (scripts/make-textures.py, pump_diamond): the housing moves
    # as the pump works, and a mark here would be left behind.
    ident = lambda x, y, z: (x, y, z)
    for x0, x1 in ((-220, -213), (270.5, 278)):  # round each end's rim, just behind the end face
        band(faces, ident, x0, x1, 100, proud=1.5)
    disc_ring(faces, ident, -220.7 - 0.4, 96, 100, -1)  # the outer edge of each end face
    disc_ring(faces, ident, 278.6 + 0.4, 96, 100, 1)


def oriented(points, normal):
    """points wound anticlockwise seen from the side normal points to (right-handed, as OBJ reads them)."""
    (ax, ay, az), (bx, by, bz), (cx, cy, cz) = points[:3]
    g = ((by - ay) * (cz - az) - (bz - az) * (cy - ay), (bz - az) * (cx - ax) - (bx - ax) * (cz - az),
         (bx - ax) * (cy - ay) - (by - ay) * (cx - ax))
    return points if sum(i * j for i, j in zip(g, normal)) > 0 else points[::-1]


def write_obj(path, source, meshes, lights):
    """meshes: (material, (positions, normals, uvs, tris)) from the game; lights: (points, normal, glows) in Unreal axes."""
    # OBJ: the importer turns Unreal's left-handed axes into its right-handed ones by negating Y.
    obj = lambda p: (p[0], -p[1], p[2])
    lines, count = ["# generated by scripts/make-lights.py from the game's %s\n" % source, "mtllib Hyperpipes.mtl\n"], 0
    for material, (positions, normals, uvs, tris) in meshes:
        lines += ["v %.4f %.4f %.4f\n" % obj(p) for p in positions]
        lines += ["vt %.6f %.6f\n" % (u, 1 - v) for u, v in uvs]  # the importer flips V back
        lines += ["vn %.5f %.5f %.5f\n" % obj(n) for n in normals]
        lines.append("usemtl %s\n" % material)
        # glTF to these OBJ axes, (x, y, z) -> (x, -z, y), is a rotation, so glTF's winding carries over unchanged.
        lines += ["f %d/%d/%d %d/%d/%d %d/%d/%d\n" % tuple(count + i + 1 for v in (a, b, c) for i in (v, v, v)) for a, b, c in tris]
        count += len(positions)
    normal_count = uv_count = count  # the game's vertices share one index for position, UV and normal
    lines += ["vt %.4f 0.5\n" % LIT, "vt %.4f 0.5\n" % BEZEL]
    lines.append("usemtl Light\n")
    for points, normal, glows in lights:
        points, normal = [obj(p) for p in points], obj(normal)
        lines += ["v %.4f %.4f %.4f\n" % p for p in oriented(points, normal)]
        lines.append("vn %.5f %.5f %.5f\n" % normal)
        normal_count += 1
        uv = uv_count + (1 if glows else 2)
        lines.append("f " + " ".join("%d/%d/%d" % (count + k + 1, uv, normal_count) for k in range(len(points))) + "\n")
        count += len(points)
    path.write_text("".join(lines))
    return sum(len(m[1][3]) for m in meshes), len(lights)


def find(name):
    found = sorted(vanilla.rglob(name + ".glb"))
    if not found:
        sys.exit("make-lights.py: export %s.glb from the game into vanilla/ first (docs/models.md)" % name)
    return found[0]


if __name__ == "__main__":
    out.mkdir(parents=True, exist_ok=True)
    (out / "Hyperpipes.mtl").write_text("".join("newmtl %s\nKd 1 1 1\n" % m for m in ("Vanilla", "Glass", "Light")))
    lights = []
    junction = read_glb(find("SM_Pipe_Junction_Cross_01"))
    junction_lights(lights, junction)
    print("Hyperjunction: %d game triangles, %d light faces" % write_obj(
        out / "SM_Hyperjunction.obj", "SM_Pipe_Junction_Cross_01", [("Vanilla", junction)], lights))
    write_obj(out / "SM_HyperjunctionLights.obj", "SM_Pipe_Junction_Cross_01", [], lights)
    lights = []
    pump = find("SM_PipePumpMk2_01")
    pump_lights(lights, read_glb(pump, 0))
    print("Hyperpump: %d game triangles, %d light faces" % write_obj(
        out / "SM_Hyperpump.obj", "SM_PipePumpMk2_01", [("Vanilla", read_glb(pump, 0)), ("Glass", read_glb(pump, 1))], lights))
    write_obj(out / "SM_HyperpumpLights.obj", "SM_PipePumpMk2_01", [], lights)
