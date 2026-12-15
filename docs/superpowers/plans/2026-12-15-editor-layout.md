# Editor Layout Implementation Plan

> Executed with one agent per task, in parallel, on disjoint files. Task 0 lands first.

**Goal:** Docked editor layout, one searchable Rendering tab, a Frame tab for render targets, and sensible outliner names.
**Architecture:** Panels stay `EditorPanel`s owned by `PanelManager`. Passes register settings as sections of `RenderingPanel` and draw them through `SettingsUI`, which applies the search filter. The Frame tab reads the transient resource cache and renders previews to plain 2D textures.
**Tech Stack:** C++17, ImGui 1.92.6 docking, D3D12, Slang.
**Spec:** docs/superpowers/specs/2026-12-15-editor-layout-design.md

## Global Constraints
- Comments: sparse, one line, `//`, sentence case, no trailing period, only for non-obvious things.
- Read the existing resource APIs before adding anything new. No new `TextureType` values.
- Accent colours come from the theme; never hard-code another accent.
- Preserve CRLF line endings. No commits.
- Type-check with `check.py`; only the coordinator runs the full build or the engine.

## Review Focus
1. A search that matches nothing shows a "no settings match" line, not an empty panel.
2. Settings that must act every frame (repeat terrain generation, recompute spectrum) keep working when their section is collapsed or filtered out.
3. Resizing the window or switching scene while a texture is selected in the Frame tab: no dangling pointer, the viewport returns to the scene if the texture is gone.
4. Closing the Frame tab costs nothing on the GPU.
5. glTF files with no names at all still give readable, non-empty labels.

## Tasks
0. **Shared pieces** (coordinator): `SettingsUI.hpp`, `RenderingPanel`, `FrameResourcesPanel`, `AssetNaming`, `EditorWidgets` helpers, icons, panel names, registration.
1. **Shell and viewport:** `ImGuiCore.*`, `EditorTheme.cpp`, `PanelManager.*`, `ViewportPanel.*`, `Engine.cpp` (camera aspect), `CMakeLists.txt` + `ImGuiSettings.ini` (layout reset).
2. **Rendering tab:** `SettingsUI.cpp`, `RenderingPanel.*`, `DebugPanel.*`, the settings callbacks in `Renderer/Passes/**`.
3. **Frame tab:** `FrameResourcesPanel.*`, `Renderer.*`, `RenderGraph/*`, new `Renderer/TexturePreview.*`, `Shaders/TexturePreview.slang`.
4. **Outliner, names, Properties:** `HierarchyPanel.*`, `InspectorPanel.*`, `AssetNaming.*`, `Model.*`, `SceneSerializer.cpp`.
5. **Asset Browser and Output Log:** `AssetBrowserPanel.*`, `ConsolePanel.*`.
6. **Integrate** (coordinator): build, screenshots per state, review.
