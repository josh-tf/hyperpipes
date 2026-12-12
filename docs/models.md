# Models and textures

Each Hyperpipe tier is the game's Mk.2 pipe with its own textures, on our copy of the game's pipe material (`M_Hyperpipe`) with a glow added, which the original has no input for. The Hyperjunction, Hyperpump and valves are the game's cross
junction, T junction, Mk.2 pump and valve with white accents in their textures, plus glowing light bands and a diamond mark on the pump, built
as a separate mesh (`scripts/make-lights.py`) that the mod attaches to the game's own mesh at runtime. The two valves share one texture; the Overflow Valve has a third light band, round its body. The game's meshes
are never re-imported (and their materials, which can't glow, are swapped for children of game materials that do: `GLOWING` in `scripts/make-assets.py`): they carry eight UV sets, and the pump's material animates its pistons through them. The game's files are not in this repo: export them once into
`vanilla/` (git-ignored) before building.

1. Install [FModel](https://fmodel.app). Settings > General: archive directory `<Satisfactory>/FactoryGame/Content/Paks`,
   UE version `GAME_UE5_6`, Custom Versions = contents of `<Satisfactory>/CommunityResources/CustomVersions.json`,
   Local Mapping File = `<Satisfactory>/CommunityResources/FactoryGame.usmap`. Restart FModel.
2. Settings > Export: Mesh Format `glTF 2.0 (binary)`, Nanite Format `Only Normal LODs`, Texture Format `PNG`.
3. Export Model on each of these into `vanilla/`:
   - `FactoryGame/Buildable/Factory/Pipeline/Mesh/SM_Pipe`
   - `FactoryGame/Buildable/Factory/PipeJunction/Mesh/SM_Pipe_Junction_Cross_01`
   - `FactoryGame/Buildable/Factory/PipeJunction/Mesh/SM_PipeJunction_T_01`
   - `FactoryGame/Buildable/Factory/PipePumpMk2/Mesh/SM_PipePumpMk2_01`
   - `FactoryGame/Buildable/Factory/PipeValve/Mesh/SM_PipeValve_01` (the Hyper Valve and Overflow Valve)
   - `FactoryGame/Buildable/Factory/FluidContainer/Mesh/SM_FluidContainer_01` and
     `FactoryGame/Buildable/Factory/IndustrialFluidContainer/Mesh/SM_IndustrialFluidContainer` (the buffers: light rings only)
4. Export these textures into `vanilla/textures/`:
   - `Pipeline/Textures/TX_PipeMK2_01_Albedo`, `TX_PipeMK2_01_Normal`, `TX_PipeMK2_01_Reflection`
   - `PipeJunction/Texture/TX_PipeJunction_01_Albedo`, `TX_PipeJunction_01_Normal`, `TX_PipeJunction_01_Reflection`
   - `PipeJunction/Texture/TX_PipeJunction_T_BC`, `TX_PipeJunction_T_Refl`, `TX_PipeJunction_T_N`, `TX_PipeJunction_T_AOMask`,
     and the material `PipeJunction/Material/MI_PipeJunction_T` (Save Properties, for its parameter names)
   - `PipePumpMk2/Textures/TX_PipePumpMk2_BC`, `TX_PipePumpMk2_N`, `TX_PipePumpMk2_Refl`
   - Everything in `PipeValve/Textures`, and the materials `PipeValve/Material/MI_PipeValve_01` and `MI_ValveWindow`
     (Save Properties, for their parameter names)
   - The build menu icons of the Mk.2 pipe, cross junction, Mk.2 pump and valve (each part's `UI` folder, the 256 or 512 px
     one), to frame our icons against.

All paths are under `FactoryGame/Content/FactoryGame/Buildable/Factory/` in FModel.

`scripts/build.sh` then runs `make-textures.py` and `make-lights.py` (both write into `assets/derived/`, git-ignored)
before the editor imports their output. The build menu icons and the mod icon are rendered
separately and committed: `uv run --with pillow python scripts/make-icons.py` (needs Blender). To look at a change without a game build, render it in Blender:

```bash
blender -b --factory-startup --python scripts/render-preview.py -- preview/angles --angles --only=junction-vs --only=pump-vs
```
