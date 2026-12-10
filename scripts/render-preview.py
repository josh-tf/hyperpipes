"""Preview render of the Hyperpipe tiers next to the game's Mk.2 pipe, in Blender (no game shaders: paint, metal and
glow are approximated). Run scripts/make-textures.py first, then:
    blender -b --factory-startup --python scripts/render-preview.py -- <out.png>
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
bpy.ops.import_scene.gltf(filepath=find("SM_Pipe.glb"))
piece = [o for o in bpy.context.scene.objects if o.type == "MESH"][0]
dims = piece.dimensions
axis = min(range(3), key=lambda i: abs(dims[i] - 1.0))  # the mesh is 1 m long, 1.5 m across
along = Vector([1.0 if i == axis else 0.0 for i in range(3)])
side = Vector([0.0, 0.0, 0.0])
side[(axis + 1) % 3 if (axis + 1) % 3 != 2 else 0] = 1.0  # a horizontal axis across the pipes


def material(name, albedo, reflection):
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
    painted.inputs["From Min"].default_value, painted.inputs["From Max"].default_value = 0.3, 0.6
    painted.inputs["To Min"].default_value, painted.inputs["To Max"].default_value = 1.0, 0.0
    links.new(bc.outputs["Alpha"], painted.inputs["Value"])
    tint = n.new("ShaderNodeMix")
    tint.data_type, tint.blend_type = "RGBA", "MULTIPLY"
    tint.inputs["Factor"].default_value = 1.0
    links.new(bc.outputs["Color"], tint.inputs["A"])
    tint.inputs["B"].default_value = (*[c * 1.6 for c in PAINT], 1)
    mix = n.new("ShaderNodeMix")
    mix.data_type = "RGBA"
    links.new(painted.outputs["Result"], mix.inputs["Factor"])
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


kinds = [("Mk.2 (game)", find("TX_PipeMK2_01_Albedo.png"), find("TX_PipeMK2_01_Reflection.png"))]
kinds += [("Mk.%d" % t, str(root / ("assets/derived/T_Hyperpipe_BC_Mk%d.png" % t)), str(root / ("assets/derived/T_Hyperpipe_Refl_Mk%d.png" % t)))
          for t in range(1, 7)]
LENGTH, GAP = 3, 2.2
for row, (name, albedo, reflection) in enumerate(kinds):
    m = material(name, albedo, reflection)
    for i in range(LENGTH):
        o = piece.copy()
        o.data = piece.data.copy()
        o.data.materials.clear()
        o.data.materials.append(m)
        o.location = along * i + side * row * GAP
        bpy.context.scene.collection.objects.link(o)
bpy.data.objects.remove(piece)

centre = along * LENGTH / 2 + side * (len(kinds) - 1) * GAP / 2
up = Vector((0, 0, 1))
cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
bpy.context.scene.collection.objects.link(cam)
cam.location = centre - along * 9 + side * -11 + up * 8
cam.rotation_euler = (centre - cam.location).to_track_quat("-Z", "Y").to_euler()
cam.data.lens = 30
bpy.context.scene.camera = cam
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
s.render.filepath = out
bpy.ops.render.render(write_still=True)
print("Preview written to", out)
