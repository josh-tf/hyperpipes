#!/usr/bin/env bash
# Usage: build.sh [Hyperpipes]. Builds that plugin for the Windows client and the Windows and Linux
# dedicated servers, merged into one zip, with the toolchain in
# ~/development/satisfactory/.toolchains (see that repo's scripts/build-linux.sh).
set -euo pipefail
ulimit -c 0
unset HYPERPIPES_SELFTEST
root=$(cd "$(dirname "$0")/.." && pwd)
plugin=${1:-Hyperpipes}
T=${TOOLCHAINS:-$HOME/development/satisfactory/.toolchains}
project="$T/sml-project/FactoryGame.uproject"
engine="$T/UnrealEngineCSS"
export WINEDEBUG=-all UE_WINE_MSVC="$T/msvc"
dest="$T/sml-project/Mods/$plugin"
rm -rf "$dest"
cp -a "$root/$plugin" "$dest"
touch "$dest/Source/$plugin/$plugin.Build.cs" # or the build tool may reuse a self-test build's
bash "$engine/Engine/Build/BatchFiles/Linux/Build.sh" FactoryEditor Linux Development "-Project=$project" -WaitMutex -MaxParallelActions=4
if [[ -f "$root/$plugin/$plugin.uplugin" ]] && grep -q '"CanContainContent": true' "$root/$plugin/$plugin.uplugin"; then
    # Generated content: start empty every build so nothing stale is cooked.
    uv run --quiet --with numpy --with pillow python "$root/scripts/make-textures.py"
    python3 "$root/scripts/make-lights.py"
    rm -rf "$dest/Content"
    mkdir -p "$dest/Content"
    "$engine/Engine/Binaries/Linux/UnrealEditor-Cmd" "$project" -run=pythonscript "-script=$root/scripts/make-assets.py" \
        -unattended -nosplash -nullrhi -DDC-ForceMemoryCache
    for asset in {Build,Desc,Recipe}_{HyperpipeMk{1..7},Hyperjunction,HyperjunctionT,Hyperpump,Hypervalve,HypervalveOverflow,Hyperbuffer,HyperbufferIndustrial} Research_HyperpipeMk{1..7} ResearchTree_Hyperpipes M_Hyperpipe MI_HyperpipeBase {MI_HyperpipeMk,T_Hyperpipe_BC_Mk,T_Hyperpipe_Refl_Mk}{1..7} MI_Hyper{junction,junctionT,pump,valve,lights} SM_Hyper{junction,junctionT,pump,valve,valveOverflow,buffer,bufferIndustrial}Lights Icon_{HyperpipeMk{1..7},Hyperjunction,HyperjunctionT,Hyperpump,Hypervalve,HypervalveOverflow,Hyperbuffer,HyperbufferIndustrial,HyperpipesResearch,HyperCategory}; do
        [[ -f "$dest/Content/$asset.uasset" ]] || { echo "Missing generated asset: $asset" >&2; exit 1; }
    done
fi
# After the content, which starts from an empty folder.
python3 "$root/scripts/localize.py" --engine "$engine" --install "$dest"
bash "$engine/Engine/Build/BatchFiles/RunUAT.sh" "-ScriptsForProject=$project" PackagePlugin "-project=$project" \
    "-DLCName=$plugin" -clientconfig=Shipping -serverconfig=Shipping -utf8output -build -nocompileeditor \
    -ubtargs=-MaxParallelActions=4 -platform=Win64 -server -serverplatform=Win64+Linux -merge
# Release set, as Teleport Logistics ships it: combined zip (SMM and ficsit), one per platform, source, checksums.
version=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["SemVersion"])' "$root/$plugin/$plugin.uplugin")
archived="$T/sml-project/Saved/ArchivedPlugins/$plugin"
# The self-test logs "SELFTEST", in UTF-16. A zip that cannot be read or lacks either platform fails too.
unzip -p "$archived/$plugin.zip" '*.so' '*.dll' | { ! LC_ALL=C grep -qaP 'S\x00?E\x00?L\x00?F\x00?T\x00?E\x00?S\x00?T'; } ||
    { echo "Self-test code in the packaged build, or no binaries to check: not a release" >&2; exit 1; }
mkdir -p "$root/dist"
cd "$root/dist"
cp "$archived/$plugin.zip" "$plugin-$version.zip"
for platform in Windows WindowsServer LinuxServer; do
    cp "$archived/$plugin-$platform.zip" "$plugin-$version-$platform.zip"
done
git -C "$root" archive --format=zip --prefix="${plugin,,}-$version/" -o "$root/dist/$plugin-$version-source.zip" HEAD
sha256sum "$plugin-$version"{,-Windows,-WindowsServer,-LinuxServer,-source}.zip > SHA256SUMS
echo "Release set in $root/dist (source zip is from HEAD; tag it before releasing):"
cat SHA256SUMS
