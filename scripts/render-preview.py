"""Preview render of the Hyperpipe tiers, junction and pump next to the game's, in Blender (no game shaders: paint, metal and
glow are approximated). Run scripts/make-textures.py first, then:
    blender -b --factory-startup --python scripts/render-preview.py -- <out.png>
    blender -b --factory-startup --python scripts/render-preview.py -- <folder> --angles  (one image per part and view)
    blender -b --factory-startup --python scripts/render-preview.py -- <folder> --media   (transparent renders for docs/media;
        scripts/make-media.py runs this and crops them)
"""
import sys
from pathlib import Path

import bpy
from mathutils import Vector

root = Path(__file__).resolve().parents[1]
out = sys.argv[sys.argv.index("--") + 1] if "--" in sys.argv else str(root / "preview" / "pipes.png")
PAINT = (0.95, 0.30, 0.07)  # the pipe's default orange (linear)


def find(name):
    found = sorted((root / "vanilla").rglob(name))
    if not found:
        raise SystemExit("Missing vanilla/" + name)
    return str(found[0])


bpy.ops.wm.read_factory_settings(use_empty=True)
derived = root / "assets" / "derived"
ACCENT = (0.83, 0.87, 1.0)   # make-textures.py's ACCENT, linear
LIQUID = (0.0, 0.85, 0.76)   # the game's pump liquid colour


def load(glb):
    bpy.ops.import_scene.gltf(filepath=find(glb))
    o = [o for o in bpy.context.selected_objects if o.type == "MESH"][0]
    bpy.context.scene.collection.objects.unlink(o) if o.name in bpy.context.scene.collection.objects else None
    for c in o.users_collection:
        c.objects.unlink(o)
    return o


def load_obj(name):
    """One of our models (scripts/make-lights.py): Unreal cm with Y negated, Z up; its slots Vanilla, [Glass,] Light."""
    bpy.ops.wm.obj_import(filepath=str(derived / (name + ".obj")), forward_axis="Y", up_axis="Z", global_scale=0.01)
    o = bpy.context.selected_objects[0]
    o.data.transform(o.matrix_basis)  # the importer puts its scale on the object; place() reads the mesh's own bounds
    o.matrix_basis.identity()
    for c in o.users_collection:
        c.objects.unlink(o)
    return o


def place(template, materials, x, y):
    """A copy of template with these materials, its bounding box centred on (x, y) and standing on the ground."""
    o = template.copy()
    o.data = template.data.copy()
    for i, m in enumerate(materials):
        o.data.materials[i] = m
    corners = [v.co for v in template.data.vertices]  # bound_box goes stale after load_obj() rescales the mesh
    lo = Vector([min(c[i] for c in corners) for i in range(3)])
    hi = Vector([max(c[i] for c in corners) for i in range(3)])
    o.location = Vector((x - (lo.x + hi.x) / 2, y - (lo.y + hi.y) / 2, -lo.z))
    bpy.context.scene.collection.objects.link(o)
    return o


def glow(name, colour):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    bsdf = m.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (*colour, 1)
    bsdf.inputs["Emission Color"].default_value = (*colour, 1)
    bsdf.inputs["Emission Strength"].default_value = 2.0
    return m


def material(name, albedo, reflection, painted_below=0.3, paint_mask=None):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    n, links = m.node_tree.nodes, m.node_tree.links
    bsdf = n["Principled BSDF"]
    bc = n.new("ShaderNodeTexImage")
    bc.image = bpy.data.images.load(albedo)
    rf = n.new("ShaderNodeTexImage")
    rf.image = bpy.data.images.load(reflection)
    rf.image.colorspace_settings.name = "Non-Color"
    split = n.new("ShaderNodeSeparateColor")
    links.new(rf.outputs["Color"], split.inputs["Color"])
    # Paint: alpha below ~0.5 is the painted shell, tinted by the paint colour over the texture's shading.
    painted = n.new("ShaderNodeMapRange")
    painted.inputs["From Min"].default_value, painted.inputs["From Max"].default_value = painted_below, painted_below + 0.1
    painted.inputs["To Min"].default_value, painted.inputs["To Max"].default_value = 1.0, 0.0
    links.new(bc.outputs["Alpha"], painted.inputs["Value"])
    if paint_mask:  # the T junction: painted where its AOMask's green is, not by albedo alpha
        ao = n.new("ShaderNodeTexImage")
        ao.image = bpy.data.images.load(paint_mask)
        ao.image.colorspace_settings.name = "Non-Color"
        ao_split = n.new("ShaderNodeSeparateColor")
        links.new(ao.outputs["Color"], ao_split.inputs["Color"])
        paint_factor = ao_split.outputs["Green"]
    else:
        paint_factor = painted.outputs["Result"]
    tint = n.new("ShaderNodeMix")
    tint.data_type, tint.blend_type = "RGBA", "MULTIPLY"
    tint.inputs["Factor"].default_value = 1.0
    links.new(bc.outputs["Color"], tint.inputs["A"])
    tint.inputs["B"].default_value = (*[c * 1.6 for c in PAINT], 1)
    mix = n.new("ShaderNodeMix")
    mix.data_type = "RGBA"
    links.new(paint_factor, mix.inputs["Factor"])
    links.new(bc.outputs["Color"], mix.inputs["A"])
    links.new(tint.outputs["Result"], mix.inputs["B"])
    links.new(mix.outputs["Result"], bsdf.inputs["Base Color"])
    links.new(split.outputs["Red"], bsdf.inputs["Metallic"])
    links.new(split.outputs["Green"], bsdf.inputs["Roughness"])
    links.new(bc.outputs["Color"], bsdf.inputs["Emission Color"])
    glow = n.new("ShaderNodeMath")
    glow.operation, glow.inputs[1].default_value = "MULTIPLY", 3.0
    links.new(split.outputs["Blue"], glow.inputs[0])
    links.new(glow.outputs["Value"], bsdf.inputs["Emission Strength"])
    return m


pipe, junction, pump = load("SM_Pipe.glb"), load("SM_Pipe_Junction_Cross_01.glb"), load("SM_PipePumpMk2_01.glb")
hyper_junction, hyper_pump, hyper_t = load_obj("SM_Hyperjunction"), load_obj("SM_Hyperpump"), load_obj("SM_HyperjunctionT")
hyper_valve, hyper_overflow = load_obj("SM_Hypervalve"), load_obj("SM_HypervalveOverflow")
lights = material("lights", str(derived / "T_Hyperlights_BC.png"), str(derived / "T_Hyperlights_Refl.png"))
tier = [material("Mk.%d" % t, str(derived / ("T_Hyperpipe_BC_Mk%d.png" % t)), str(derived / ("T_Hyperpipe_Refl_Mk%d.png" % t))) for t in range(1, 8)]
hyperjunction = [material("hyperjunction", str(derived / "T_Hyperjunction_BC.png"), str(derived / "T_Hyperjunction_Refl.png")), lights]
hyperjunction_t = [material("hyperjunctionT", str(derived / "T_HyperjunctionT_BC.png"), str(derived / "T_HyperjunctionT_Refl.png"),
                            paint_mask=str(derived / "T_HyperjunctionT_AOMasks.png")), lights]
hyperpump = [material("hyperpump", str(derived / "T_Hyperpump_BC.png"), str(derived / "T_Hyperpump_Refl.png"), 0.5), glow("hyperliquid", ACCENT), lights]
hypervalve = [material("hypervalve", str(derived / "T_Hypervalve_BC.png"), str(derived / "T_Hypervalve_Refl.png"), 0.5),
              material("gauge", str(derived / "GaugePreview_BC.png"), str(derived / "GaugePreview_Refl.png")), lights]
game_pump = [material("pump", find("TX_PipePumpMk2_BC.png"), find("TX_PipePumpMk2_Refl.png"), 0.5), glow("liquid", LIQUID)]
game_junction = [material("junction", find("TX_PipeJunction_01_Albedo.png"), find("TX_PipeJunction_01_Reflection.png"))]
cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
bpy.context.scene.collection.objects.link(cam)
bpy.context.scene.camera = cam


def aim(centre, offset, lens):
    cam.location = centre + offset
    cam.rotation_euler = (-offset).to_track_quat("-Z", "Y").to_euler()
    cam.data.lens = lens


if not {"--angles", "--media", "--icons"} & set(sys.argv):
    # Pipe runs, 4 m each: the game's Mk.2 in front, then Mk.1 to Mk.6 and the Flux.
    game = material("Mk.2 (game)", find("TX_PipeMK2_01_Albedo.png"), find("TX_PipeMK2_01_Reflection.png"))
    for row, m in enumerate([game] + tier):
        for i in range(4):
            place(pipe, [m], i + 0.5, row * 2.2)
    # Junctions and pumps beside them: the game's in front, ours behind.
    place(junction, game_junction, 7, 1)
    place(pump, game_pump, 12, 1)
    place(hyper_junction, hyperjunction, 7, 10)
    place(hyper_pump, hyperpump, 12, 10)
    bpy.ops.mesh.primitive_plane_add(size=60, location=(7, 7, 0))
    floor = bpy.data.materials.new("floor")
    floor.use_nodes = True
    floor.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.12, 0.12, 0.13, 1)
    bpy.context.object.data.materials.append(floor)
    aim(Vector((7.5, 8, 1)), Vector((-9, -15, 12)), 28)
sun = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN"))
sun.data.energy = 3.0
sun.rotation_euler = (0.9, 0.3, 0.8)
bpy.context.scene.collection.objects.link(sun)
world = bpy.data.worlds.new("w")
world.use_nodes = True
world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.05, 0.06, 0.08, 1)
world.node_tree.nodes["Background"].inputs["Strength"].default_value = 1.0
bpy.context.scene.world = world
s = bpy.context.scene
s.render.engine = "CYCLES"
s.cycles.device = "CPU"
s.cycles.samples = 64
s.cycles.use_denoising = False  # the Debian build has no OpenImageDenoise

s.render.resolution_x, s.render.resolution_y = 1600, 1000
if "--media" in sys.argv or "--icons" in sys.argv:
    # One subject at a time on a transparent background, from the same three-quarter view.
    s.render.film_transparent = True
    s.cycles.samples = 96
    fill = bpy.data.objects.new("fill", bpy.data.lights.new("fill", "SUN"))
    fill.data.energy = 1.2
    fill.rotation_euler = (0.9, 0.3, 0.8 + 3.14159)
    bpy.context.scene.collection.objects.link(fill)
    subjects = {"pipe-mk%d" % (t + 1): ([place(pipe, [tier[t]], x - 1.5, 0) for x in range(4)], 1400, 800) for t in range(7)}
    # Mk.1, Mk.6 and the Flux side by side, three pieces each, for the banner.
    subjects["pipe-runs"] = ([place(pipe, [tier[t]], x - 3.5, (1 - i) * 1.6) for i, t in enumerate((0, 5, 6)) for x in range(8)], 1800, 1000)
    subjects["junction"] = ([place(hyper_junction, hyperjunction, 0, 0)], 1000, 1000)
    subjects["pump"] = ([place(hyper_pump, hyperpump, 0, 0)], 1400, 1000)
    view = (-0.55, -1, 0.75)
    if "--media" in sys.argv:
        # The T as well, for the parts graphic. The buffers keep the game's texture-array material, which Blender can't
        # read, so make-media.py takes their game icons instead.
        subjects["junction-t"] = ([place(hyper_t, hyperjunction_t, 0, 0)], 1000, 1000)
    if "--icons" in sys.argv:
        # Square build menu icons (scripts/make-icons.py): four pieces, end cap towards the viewer, as the game's pipe icon.
        for o in subjects["pipe-runs"][0] + [o for t in range(7) for o in subjects["pipe-mk%d" % (t + 1)][0]]:
            bpy.data.objects.remove(o)
        subjects = {k: v for k, v in subjects.items() if not k.startswith("pipe")}
        subjects.update({"HyperpipeMk%d" % (t + 1): ([place(pipe, [tier[t]], x - 1.5, 0) for x in range(4)], 600, 600) for t in range(7)})
        subjects["HyperpipesResearch"] = ([place(pipe, [tier[t]], x - 1.5, (1 - i) * 1.6) for i, t in enumerate((0, 5, 6)) for x in range(4)], 600, 600)
        subjects["Hyperjunction"], subjects["Hyperpump"] = subjects.pop("junction"), subjects.pop("pump")
        subjects["HyperjunctionT"] = ([place(hyper_t, hyperjunction_t, 0, 0)], 600, 600)
        subjects["Hypervalve"] = ([place(hyper_valve, hypervalve, 0, 0)], 600, 600)
        subjects["HypervalveOverflow"] = ([place(hyper_overflow, hypervalve, 0, 0)], 600, 600)
        view = (-0.8, -1, 0.4)
    for o in (pipe, junction, pump, hyper_junction, hyper_pump, hyper_t, hyper_valve, hyper_overflow):
        bpy.data.objects.remove(o)
    Path(out).mkdir(parents=True, exist_ok=True)
    for name, (objects, w, h) in subjects.items():
        for other, _, _ in subjects.values():
            for o in other:
                o.hide_render = other is not objects
        s.render.resolution_x, s.render.resolution_y = w, h
        points = [o.location + v.co for o in objects for v in o.data.vertices]  # place() only moves; bound_box can be stale
        lo = [min(p[i] for p in points) for i in range(3)]
        hi = [max(p[i] for p in points) for i in range(3)]
        centre = Vector([(a + b) / 2 for a, b in zip(lo, hi)])
        size = max(b - a for a, b in zip(lo, hi))
        # The T's branch points to -Y in the game (+Y here, after the OBJ axis flip): view it from that side.
        aim(centre, Vector((view[0], -view[1], view[2]) if name in ("HyperjunctionT", "junction-t") else view).normalized() * size * 2.2, 35)
        s.render.filepath = str(Path(out) / (("Icon_%s.png" if "--icons" in sys.argv else "render-%s.png") % name))
        bpy.ops.render.render(write_still=True)
    print("Media renders written to", out)
elif "--angles" not in sys.argv:
    for o in (pipe, junction, pump, hyper_junction, hyper_pump, hyper_t, hyper_valve, hyper_overflow):
        bpy.data.objects.remove(o)
    s.render.filepath = out
    bpy.ops.render.render(write_still=True)
    print("Preview written to", out)
else:
    # Every side of each part, one image per view, into the folder given.
    subjects = {
        "pipe-mk6": [place(pipe, [tier[5]], x, 0) for x in (-1, 0, 1)],
        "pipe-flux": [place(pipe, [tier[6]], x, 0) for x in (-1, 0, 1)],
        "junction": [place(hyper_junction, hyperjunction, 0, 0)],
        "junction-t": [place(hyper_t, hyperjunction_t, 0, 0)],
        "pump": [place(hyper_pump, hyperpump, 0, 0)],
        "valve": [place(hyper_valve, hypervalve, 0, 0)],
        "valve-overflow": [place(hyper_overflow, hypervalve, 0, 0)],
        # The game's beside ours: vanilla at -Y (left in the end view, nearer in the others), ours at +Y.
        "junction-vs": [place(junction, game_junction, 0, -1.9), place(hyper_junction, hyperjunction, 0, 1.9)],
        "pump-vs": [place(pump, game_pump, 0, -2.4), place(hyper_pump, hyperpump, 0, 2.4)],
    }
    compare_views = {"end": (1, 0, 0.25), "high": (0.45, -1, 0.9), "top": (0.001, -0.001, 1), "low": (-0.5, -1, 0.35)}
    for o in (pipe, junction, pump, hyper_junction, hyper_pump, hyper_t, hyper_valve, hyper_overflow):
        bpy.data.objects.remove(o)
    views = {"front": (0, -1, 0.2), "back": (0, 1, 0.2), "left": (-1, 0, 0.2), "right": (1, 0, 0.2), "top": (0.001, -0.001, 1),
             "three-quarter": (-1, -1, 0.7)}
    s.render.resolution_x, s.render.resolution_y = 640, 480
    fill = bpy.data.objects.new("fill", bpy.data.lights.new("fill", "SUN"))  # so the far side isn't black
    fill.data.energy = 1.5
    fill.rotation_euler = (0.9, 0.3, 0.8 + 3.14159)
    bpy.context.scene.collection.objects.link(fill)
    s.cycles.samples = 40
    Path(out).mkdir(parents=True, exist_ok=True)
    only = [arg[7:] for arg in sys.argv if arg.startswith("--only=")]  # e.g. --only=junction
    for name, objects in subjects.items():
        if only and name not in only:
            continue
        for other in subjects.values():
            for o in other:
                o.hide_render = other is not objects
        size = max(max(o.dimensions) for o in objects) * (3 if name.startswith("pipe") else 2.1 if name.endswith("-vs") else 1)
        centre = Vector((0, 0, max(o.dimensions.z for o in objects) / 2))
        for view, direction in (compare_views if name.endswith("-vs") else views).items():
            aim(centre, Vector(direction).normalized() * size * 1.3, 35)
            s.render.filepath = str(Path(out) / ("%s_%s.png" % (name, view)))
            bpy.ops.render.render(write_still=True)
    print("Angles written to", out)
