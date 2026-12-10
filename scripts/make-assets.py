"""Run inside the CSS Unreal Editor: creates Hyperpipes' Blueprint classes and research tree.

Each part is an empty child of its vanilla buildable (so it keeps the hologram, model and behaviour), plus a build menu
descriptor and a recipe. Names, limits, costs and unlocks are set at runtime (Hyperpipes.cpp).
"""
import unreal

TIERS = range(1, 7)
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
    ("Hyperjunction", "PipeJunction/Build_PipelineJunction_Cross"), ("Hyperpump", "PipePumpMk2/Build_PipelinePumpMK2")]
for name, parent in PARTS:
    blueprint("Build_" + name, unreal.EditorAssetLibrary.load_blueprint_class(base + parent))
    blueprint("Desc_" + name, unreal.load_class(None, "/Script/Hyperpipes.HyperpipesDescriptor"))
    blueprint("Recipe_" + name, unreal.load_class(None, "/Script/Hyperpipes.HyperpipesRecipe"))
for tier in TIERS:
    blueprint("Research_HyperpipeMk%d" % tier, unreal.load_class(None, "/Script/Hyperpipes.HyperpipesSchematic"))

# Tier looks: the game's Mk.2 pipe material with our colour and reflection textures (scripts/make-textures.py writes
# them into assets/derived); its normal map comes from the parent.
from pathlib import Path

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
pipe_material = unreal.EditorAssetLibrary.load_asset(base + "Pipeline/Material/MI_PipeMK2")
if pipe_material is None:
    raise RuntimeError("Missing the game's MI_PipeMK2")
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
for name, text in (("mDisplayName", "Hyperpipes"), ("mPreUnlockDisplayName", "Hyperpipes"),
                   ("mPreUnlockDescription", "Pipes far faster than Mk.2."),
                   ("mPostUnlockDescription", "Pipes far faster than Mk.2, with a junction and a pump that keep up.")):
    tree_defaults.set_editor_property(name, text)
unreal.BlueprintEditorLibrary.compile_blueprint(tree)
if not unreal.EditorAssetLibrary.save_loaded_asset(tree):
    raise RuntimeError("Could not save the research tree")
if len(unreal.FGResearchTree.get_nodes(tree.generated_class())) != len(TIERS):
    raise RuntimeError("The research tree lost its nodes")
unreal.log("Hyperpipes: classes and research tree created")
