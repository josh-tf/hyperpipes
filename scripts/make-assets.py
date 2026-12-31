"""Run inside the CSS Unreal Editor: creates Hyperpipes' Blueprint classes and research tree.

Each part is an empty child of its vanilla buildable (so it keeps the hologram, model and behaviour), plus a build menu
descriptor and a recipe. Names, limits, costs and unlocks are set at runtime (Hyperpipes.cpp).
"""
from pathlib import Path

import unreal

TIERS = range(1, 8)  # Mk.1 to Mk.6, then the Flux as Mk7
tools = unreal.AssetToolsHelpers.get_asset_tools()
base = "/Game/FactoryGame/Buildable/Factory/"


def blueprint(name, parent_class):
    if parent_class is None:
        raise RuntimeError("Missing parent class for " + name)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent_class)
    asset = tools.create_asset(name, "/Hyperpipes", unreal.Blueprint, factory)
    if asset is None:
        raise RuntimeError("Could not create " + name)
    unreal.BlueprintEditorLibrary.compile_blueprint(asset)
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset):
        raise RuntimeError("Could not save " + name)
    return asset


PARTS = [("HyperpipeMk%d" % tier, "PipelineMk2/Build_PipelineMK2") for tier in TIERS] + [
    ("Hyperjunction", "PipeJunction/Build_PipelineJunction_Cross"), ("HyperjunctionT", "PipeJunction/Build_PipelineJunction_T"),
    ("Hyperpump", "PipePumpMk2/Build_PipelinePumpMK2"), ("Hypervalve", "PipeValve/Build_Valve"), ("HypervalveOverflow", "PipeValve/Build_Valve"),
    ("Hyperbuffer", "StorageTank/Build_PipeStorageTank"),
    ("HyperbufferIndustrial", "IndustrialFluidContainer/Build_IndustrialTank")]
for name, parent in PARTS:
    blueprint("Build_" + name, unreal.EditorAssetLibrary.load_blueprint_class(base + parent))
    blueprint("Desc_" + name, unreal.load_class(None, "/Script/Hyperpipes.HyperpipesDescriptor"))
    blueprint("Recipe_" + name, unreal.load_class(None, "/Script/Hyperpipes.HyperpipesRecipe"))
for tier in TIERS:
    blueprint("Research_HyperpipeMk%d" % tier, unreal.load_class(None, "/Script/Hyperpipes.HyperpipesSchematic"))

# Tier looks: the game's Mk.2 pipe material, plus a glow, with our colour and reflection textures
# (scripts/make-textures.py writes them into assets/derived).

def table_text(key):
    """Translatable text from the string table Hyperpipes.cpp registers; a plain Python string would stay English."""
    text = unreal.TextLibrary.text_from_string_table("Hyperpipes", key)
    if not text.is_from_string_table() or "MISSING" in str(text):
        raise RuntimeError("No string table entry " + key)
    return text


derived = Path(__file__).resolve().parents[1] / "assets" / "derived"
tasks = []
for tier in TIERS:
    for kind in ("BC", "Refl"):
        task = unreal.AssetImportTask()
        task.filename = str(derived / ("T_Hyperpipe_%s_Mk%d.png" % (kind, tier)))
        task.destination_path, task.automated, task.replace_existing, task.save = "/Hyperpipes", True, True, True
        tasks.append(task)
tools.import_asset_tasks(tasks)
L = unreal.MaterialEditingLibrary
# The game's pipe material has no emissive input, so a glow needs our own copy of it: M_Hyperpipe is the game's master
# with the tier colour, masked by the reflection texture's blue channel (unused by the game), wired to emissive.
PIPE_GLOW = 6.0
pipe_master = unreal.EditorAssetLibrary.duplicate_asset(base + "Pipeline/Material/MMU_Pipeline", "/Hyperpipes/M_Hyperpipe")
if pipe_master is None:
    raise RuntimeError("Could not copy the game's MMU_Pipeline")
nodes = [node for node in unreal.ObjectIterator(unreal.MaterialExpression) if node.get_outermost() == pipe_master.get_outermost()]
samples = {str(node.get_editor_property("parameter_name")): node for node in nodes if isinstance(node, unreal.MaterialExpressionTextureSampleParameter2D)}
outputs = [node for node in nodes if isinstance(node, unreal.MaterialExpressionMakeMaterialAttributes)]
if len(outputs) != 1 or not {"Albedo", "Roghness"} <= set(samples):
    raise RuntimeError("MMU_Pipeline is not laid out as expected")
masked = L.create_material_expression(pipe_master, unreal.MaterialExpressionMultiply)
strength = L.create_material_expression(pipe_master, unreal.MaterialExpressionScalarParameter)
strength.set_editor_property("parameter_name", "HyperGlow")
strength.set_editor_property("default_value", PIPE_GLOW)
glow = L.create_material_expression(pipe_master, unreal.MaterialExpressionMultiply)
for source, output, target, pin in ((samples["Albedo"], "RGB", masked, "A"), (samples["Roghness"], "B", masked, "B"),
                                    (masked, "", glow, "A"), (strength, "", glow, "B"), (glow, "", outputs[0], "EmissiveColor")):
    if not L.connect_material_expressions(source, output, target, pin):
        raise RuntimeError("Could not wire the pipe glow: %s to %s" % (source.get_name(), pin))
L.recompile_material(pipe_master)
if not unreal.EditorAssetLibrary.save_loaded_asset(pipe_master):
    raise RuntimeError("Could not save M_Hyperpipe")
# The game's MI_PipelineBase on that copy: where the spline data sits in each instance. Values from the shipped game
# (FModel), because the modding project's copy is older and its offsets stop pipes bending.
pipe_material = tools.create_asset("MI_HyperpipeBase", "/Hyperpipes", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
L.set_material_instance_parent(pipe_material, pipe_master)
for name, value in {"Length": 400, "StartPosId": 0, "StartTangentID": 3, "EndPosID": 6, "EndTangent": 9, "InstanceScaleID": 15, "DefaultOffset": 20}.items():
    L.set_material_instance_scalar_parameter_value(pipe_material, name, value)
    if L.get_material_instance_scalar_parameter_value(pipe_material, name) != value:
        raise RuntimeError("MI_HyperpipeBase did not take " + name)
L.set_material_instance_vector_parameter_value(pipe_material, "SplineDir", unreal.LinearColor(1, 0, 0, 1))
L.set_material_instance_vector_parameter_value(pipe_material, "UpVector", unreal.LinearColor(0, 0, 1, 1))
for switch in ("bUsePerInstanceCustomDataForUpVector", "bUsePrimitiveCustomData"):
    L.set_material_instance_static_switch_parameter_value(pipe_material, switch, True)
    if not L.get_material_instance_static_switch_parameter_value(pipe_material, switch):
        raise RuntimeError("MI_HyperpipeBase did not take " + switch)
L.update_material_instance(pipe_material)
if not unreal.EditorAssetLibrary.save_loaded_asset(pipe_material):
    raise RuntimeError("Could not save MI_HyperpipeBase")
pipe_normal = unreal.EditorAssetLibrary.load_asset(base + "Pipeline/Textures/TX_PipeMK2_01_Normal")
if pipe_normal is None:
    raise RuntimeError("Missing the game's TX_PipeMK2_01_Normal")
for tier in TIERS:
    colour = unreal.EditorAssetLibrary.load_asset("/Hyperpipes/T_Hyperpipe_BC_Mk%d" % tier)
    reflection = unreal.EditorAssetLibrary.load_asset("/Hyperpipes/T_Hyperpipe_Refl_Mk%d" % tier)
    if colour is None or reflection is None:
        raise RuntimeError("Texture import failed for Mk.%d" % tier)
    reflection.set_editor_property("srgb", False)
    reflection.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    unreal.EditorAssetLibrary.save_loaded_asset(reflection)
    material = tools.create_asset("MI_HyperpipeMk%d" % tier, "/Hyperpipes", unreal.MaterialInstanceConstant,
                                  unreal.MaterialInstanceConstantFactoryNew())
    L.set_material_instance_parent(material, pipe_material)
    L.set_material_instance_texture_parameter_value(material, "Albedo", colour)
    L.set_material_instance_texture_parameter_value(material, "Roghness", reflection)  # sic, the game's name
    L.set_material_instance_texture_parameter_value(material, "Normal", pipe_normal)
    L.set_material_instance_scalar_parameter_value(material, "MaskOffset", -0.351)  # as on the game's MI_PipeMK2
    L.update_material_instance(material)
    if not unreal.EditorAssetLibrary.save_loaded_asset(material):
        raise RuntimeError("Could not save MI_HyperpipeMk%d" % tier)
    pipe = unreal.EditorAssetLibrary.load_asset("/Hyperpipes/Build_HyperpipeMk%d" % tier)
    unreal.get_default_object(pipe.generated_class()).set_editor_property("mSplineMeshMaterial", material)
    unreal.BlueprintEditorLibrary.compile_blueprint(pipe)
    if not unreal.EditorAssetLibrary.save_loaded_asset(pipe):
        raise RuntimeError("Could not save Build_HyperpipeMk%d" % tier)
    if unreal.get_default_object(pipe.generated_class()).get_editor_property("mSplineMeshMaterial") != material:
        raise RuntimeError("Build_HyperpipeMk%d did not keep its material" % tier)

# Hyperjunction and Hyperpump: the game's own meshes keep their eight UV sets (the pump's material animates its pistons
# through them), so they are not re-imported. Hyperpipes.cpp gives them these materials, child instances of the game's
# own with our textures (scripts/make-textures.py), and attaches our light bands (scripts/make-lights.py) to each.
ACCENT_GLOW = unreal.LinearColor(1.25, 1.3, 1.5, 1.0)  # the accent white, a little past 1 so it blooms softly (violet washed out above 1)
# Multiplied by "Emissive Strenght" (2 to 3 in vanilla): about as bright as the white Flux pipe (PIPE_GLOW).
GLOW_STRENGTH = {"Emissive Strenght": 4.0}
# The game's junction and valve materials have their glow switched off (UseEmissive), and a switch can't be changed here:
# the modding project's master material is a stub. So ours are children of the game's materials that match them in every
# other switch and do glow: the Mk.1 lift's (paint in the albedo's alpha, as the cross junction and the valve) and the
# storage shelf's (paint in the AOMasks, as the T). The light bands use the Dimensional Depot's.
GLOWING = {"legacy": "ConveyorLiftMk1/Material/MI_ConveyorLift", "masks": "StoragePlayer/Material/MI_StorageShelf",
           "lights": "CentralStorage/Material/MI_CentralStorage_01"}
mesh_options = unreal.FbxImportUI()
mesh_options.import_mesh = True
mesh_options.import_as_skeletal = False
mesh_options.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
mesh_options.import_materials = False
mesh_options.import_textures = False
mesh_options.static_mesh_import_data.combine_meshes = True
mesh_options.static_mesh_import_data.auto_generate_collision = False  # the game's mesh beneath does the colliding
mesh_options.static_mesh_import_data.generate_lightmap_u_vs = False
mesh_options.static_mesh_import_data.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS


def import_task(filename, options=None, factory=None):
    task = unreal.AssetImportTask()
    task.filename = str(derived / filename)
    task.destination_path, task.automated, task.replace_existing, task.save = "/Hyperpipes", True, True, True
    if options:
        task.options = options
    if factory:
        task.factory = factory
    return task


def load(name):
    """One of ours, or the game's by its path under Factory/."""
    asset = unreal.EditorAssetLibrary.load_asset((base if "/" in name else "/Hyperpipes/") + name)
    if asset is None:
        raise RuntimeError("Import failed: " + name)
    return asset


def material_instance(name, parent_path, textures, vectors, scalars=None):
    parent = unreal.EditorAssetLibrary.load_asset(base + parent_path)
    if parent is None:
        raise RuntimeError("Missing the game's " + parent_path)
    material = tools.create_asset(name, "/Hyperpipes", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    L.set_material_instance_parent(material, parent)
    if "Emissive Color" in vectors:
        for switch, wanted in (("UseEmissive", True), ("bShouldReactToPower", False), ("bUseSeccondaryAsEmissiveColor", False)):
            if L.get_material_instance_static_switch_parameter_value(material, switch) != wanted:
                raise RuntimeError("%s would not glow: %s is not %s" % (name, switch, wanted))
    # The setters' return values are unreliable (False for parameters that exist), so each value is read back instead.
    for parameter, texture in textures.items():
        L.set_material_instance_texture_parameter_value(material, parameter, load(texture))
    for parameter, colour in vectors.items():
        L.set_material_instance_vector_parameter_value(material, parameter, colour)
    for parameter, value in (scalars or {}).items():
        L.set_material_instance_scalar_parameter_value(material, parameter, value)
    L.update_material_instance(material)
    for parameter, value in (scalars or {}).items():
        if abs(L.get_material_instance_scalar_parameter_value(material, parameter) - value) > 1e-3:
            raise RuntimeError("%s did not take %s" % (name, parameter))
    for parameter, texture in textures.items():
        if L.get_material_instance_texture_parameter_value(material, parameter) != load(texture):
            raise RuntimeError("%s did not take texture %s" % (name, parameter))
    for parameter, colour in vectors.items():
        got = L.get_material_instance_vector_parameter_value(material, parameter)
        if max(abs(got.r - colour.r), abs(got.g - colour.g), abs(got.b - colour.b)) > 1e-3:
            raise RuntimeError("%s did not take colour %s" % (name, parameter))
    if not unreal.EditorAssetLibrary.save_loaded_asset(material):
        raise RuntimeError("Could not save " + name)
    return material


LIGHT_MESHES = ("SM_HyperjunctionLights", "SM_HyperjunctionTLights", "SM_HyperpumpLights", "SM_HypervalveLights", "SM_HypervalveOverflowLights",
                "SM_HyperbufferLights", "SM_HyperbufferIndustrialLights")
TEXTURES = ["T_Hyperjunction_BC", "T_Hyperjunction_Refl", "T_HyperjunctionT_BC", "T_HyperjunctionT_Refl", "T_HyperjunctionT_AOMasks", "T_Hyperpump_BC", "T_Hyperpump_Refl", "T_Hypervalve_BC", "T_Hypervalve_Refl", "T_Hyperlights_BC",
            "T_Hyperlights_Refl", "T_Hyperlights_AOMasks", "T_Hyperlights_N"]
tools.import_asset_tasks([import_task(name + ".obj", mesh_options, unreal.FbxFactory()) for name in LIGHT_MESHES]
                         + [import_task(name + ".png") for name in TEXTURES])
for name in TEXTURES:
    texture = load(name)
    if name.endswith(("_Refl", "_AOMasks")):
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    elif name.endswith("_N"):
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
    if name.startswith("T_Hyperlights"):
        texture.set_editor_property("filter", unreal.TextureFilter.TF_NEAREST)  # 16 px bands: keep their edges hard
    unreal.EditorAssetLibrary.save_loaded_asset(texture)
material_instance("MI_Hyperjunction", GLOWING["legacy"],
                  {"Albedo": "T_Hyperjunction_BC", "ReflectionMap": "T_Hyperjunction_Refl",
                   "Normal": "PipeJunction/Texture/TX_PipeJunction_01_Normal"}, {"Emissive Color": ACCENT_GLOW}, GLOW_STRENGTH)
material_instance("MI_HyperjunctionT", GLOWING["masks"],
                  {"Albedo": "T_HyperjunctionT_BC", "ReflectionMap": "T_HyperjunctionT_Refl", "AOMasks": "T_HyperjunctionT_AOMasks",
                   "Normal": "PipeJunction/Texture/TX_PipeJunction_T_N"}, {"Emissive Color": ACCENT_GLOW}, GLOW_STRENGTH)
material_instance("MI_Hyperpump", "PipePumpMk2/Material/MI_Pump_MK2",
                  {"Albedo": "T_Hyperpump_BC", "Relf": "T_Hyperpump_Refl"}, {"LiquidColor": ACCENT_GLOW})
material_instance("MI_Hypervalve", GLOWING["legacy"],
                  {"Albedo": "T_Hypervalve_BC", "ReflectionMap": "T_Hypervalve_Refl", "Normal": "PipeValve/Textures/TX_PipeValve_01_N"}, {"Emissive Color": ACCENT_GLOW}, GLOW_STRENGTH)
lights = material_instance("MI_Hyperlights", GLOWING["lights"],
                           {"Albedo": "T_Hyperlights_BC", "ReflectionMap": "T_Hyperlights_Refl", "AOMasks": "T_Hyperlights_AOMasks",
                            "Normal": "T_Hyperlights_N"}, {"Emissive Color": ACCENT_GLOW}, GLOW_STRENGTH)
for name, low, high in (("SM_HyperjunctionLights", 120, 140), ("SM_HyperjunctionTLights", 120, 140), ("SM_HyperpumpLights", 240, 260),
                        ("SM_HypervalveLights", 105, 115), ("SM_HypervalveOverflowLights", 105, 115),
                        ("SM_HyperbufferLights", 200, 220), ("SM_HyperbufferIndustrialLights", 575, 595)):
    mesh = load(name)
    extent = mesh.get_bounds().box_extent  # half the bands' span along X: junction 129 cm, pump 250 cm, valves 110 cm, buffers 210 and 584 cm
    if not low < extent.x < high:
        raise RuntimeError("%s was imported with the wrong size or axes: %s" % (name, extent))
    if len(mesh.static_materials) != 1:
        raise RuntimeError("%s has %d material slots, expected 1" % (name, len(mesh.static_materials)))
    mesh.set_material(0, lights)
    if not unreal.EditorAssetLibrary.save_loaded_asset(mesh):
        raise RuntimeError("Could not save " + name)

# Build menu, research and MAM icons, rendered by scripts/make-icons.py into assets/icons (committed: the build box
# renders them with Blender, which the build does not need). Hyperpipes.cpp loads them by name.
ICONS = ["HyperpipeMk%d" % tier for tier in TIERS] + ["Hyperjunction", "HyperjunctionT", "Hyperpump", "Hypervalve", "HypervalveOverflow", "Hyperbuffer", "HyperbufferIndustrial", "HyperpipesResearch",
         "HyperCategory"]  # the shared Hyper build menu tab
icon_dir = Path(__file__).resolve().parents[1] / "assets" / "icons"
icon_tasks = []
for name in ICONS:
    task = import_task("Icon_%s.png" % name)
    task.filename = str(icon_dir / ("Icon_%s.png" % name))
    icon_tasks.append(task)
tools.import_asset_tasks(icon_tasks)
for name in ICONS:
    icon = load("Icon_" + name)
    icon.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    icon.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    # Mips, as the game's own icons have: the build menu draws them at about 85 px, and without mips they look jagged.
    icon.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    icon.set_editor_property("never_stream", True)
    unreal.EditorAssetLibrary.save_loaded_asset(icon)

# The MAM research tree: one column, Mk.1 at the top, each leading to the next. The node data is a Blueprint struct,
# so it is filled in from text with the game's own field names (as Hyperbelt's make-assets.py).
X, Y = "X_2_3FF107F84D30EB52DD50898C7D2CAD67", "Y_4_F18C5B824136D7759146338CAA496F0A"


def coordinate(row):
    return "(%s=3,%s=%d)" % (X, Y, row)


tree = blueprint("ResearchTree_Hyperpipes", unreal.FGResearchTree)
tree_class = tree.generated_class()
tree_defaults = unreal.get_default_object(tree_class)
node_class = unreal.EditorAssetLibrary.load_blueprint_class("/Game/FactoryGame/Schematics/Research/BPD_ResearchTreeNode")
nodes = []
for tier in TIERS:
    row = tier - 1
    data = ["Schematic_27_3663A42446FDB4387D0C81AFC23E225B=\"/Script/Engine.BlueprintGeneratedClass'/Hyperpipes/Research_HyperpipeMk%d.Research_HyperpipeMk%d_C'\"" % (tier, tier),
            "Coordinates_23_5A3DE6C040C7026EDEA49E9CE8612292=" + coordinate(row)]
    if row > 0:
        data.append("Parents_20_7A099B96409362536B743BA1CC77C234=(%s)" % coordinate(row - 1))
    if tier < TIERS[-1]:
        data.append("ChildrenAndRoads_34_758C9E0D4F09DAF4BBAD309358952A0A=((%s, (Points_10_9533B9104470D8E053E7ACA5C4C9F865=(%s))))"
                    % (coordinate(row + 1), coordinate(row + 1)))
    node = unreal.new_object(node_class, outer=tree_defaults, name="HyperpipeNodeMk%d" % tier)
    struct = node.get_editor_property("mNodeDataStruct")
    struct.import_text("(" + ",".join(data) + ")")
    node.set_editor_property("mNodeDataStruct", struct)
    if "Research_HyperpipeMk%d" % tier not in node.get_editor_property("mNodeDataStruct").export_text():
        raise RuntimeError("Research node Mk.%d did not take its data" % tier)
    nodes.append(node)
unreal.FGResearchTree.set_nodes(tree_class, nodes)
for name, key in (("mDisplayName", "ResearchTree"), ("mPreUnlockDisplayName", "ResearchTree"),
                  ("mPreUnlockDescription", "ResearchTreeBefore"), ("mPostUnlockDescription", "ResearchTreeAfter")):
    tree_defaults.set_editor_property(name, table_text(key))
unreal.BlueprintEditorLibrary.compile_blueprint(tree)
if not unreal.EditorAssetLibrary.save_loaded_asset(tree):
    raise RuntimeError("Could not save the research tree")
if len(unreal.FGResearchTree.get_nodes(tree.generated_class())) != len(TIERS):
    raise RuntimeError("The research tree lost its nodes")
# World textures load whole: streamed ones show dark, blurry low mips for a moment where a building is first placed.
for path in unreal.EditorAssetLibrary.list_assets("/Hyperpipes", recursive=True):
    texture = unreal.EditorAssetLibrary.load_asset(path)
    if isinstance(texture, unreal.Texture2D) and texture.get_editor_property("lod_group") != unreal.TextureGroup.TEXTUREGROUP_UI:
        texture.set_editor_property("never_stream", True)
        unreal.EditorAssetLibrary.save_loaded_asset(texture)
unreal.log("Hyperpipes: classes and research tree created")
