# SkyBuild co-op bridge

Skyrim Together But Better syncs what players build and sculpt with
[SkyBuild - Real Building In Skyrim](https://www.nexusmods.com/skyrimspecialedition/mods/196275) by sokco816.
SkyBuild has no interface for other mods, so the release zip ships a patched `SkyBuild.dll` that adds a small
co-op bridge (`SkyBuildCoop_GetAPI`). SkyBuild never talks to the network itself; the add-on reads changes through the
bridge and sends them through the Skyrim Together server.

`skybuild-coop-bridge.patch` is the complete source change. It applies to
[Sokco/SkyBuild](https://github.com/Sokco/SkyBuild) commit `802b7a1` (SkyBuild 0.0.3b), which is GPL-3.0 like this
repository:

```
git clone https://github.com/Sokco/SkyBuild
cd SkyBuild
git checkout 802b7a1
git apply path/to/skybuild-coop-bridge.patch
```

Then build SkyBuild as its own README describes (CMake preset with vcpkg). The patch:

- adds `src/coop/` (the C interface `SkyBuildCoopAPI.h` and its implementation),
- reports placed, moved and removed objects from `BuildingManager`, and finished terrain strokes, undo, redo and restore
  from `TerrainTool`, and can apply the same changes when they come from another player,
- stores which objects are shared in its own co-save record (`COOP`),
- uses SKSE's shared trampoline in `src/naming/ReferenceNames.cpp`, because a private trampoline failed to allocate when
  running next to Skyrim Together.

Without the patched DLL the game and SkyBuild still work, but builds and terrain stay local and the add-on shows a
notice once.
