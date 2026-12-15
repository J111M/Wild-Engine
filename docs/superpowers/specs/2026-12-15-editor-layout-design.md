# Editor layout, Rendering tab, Frame tab and outliner names

Approved by Jim on 2026-12-15.

**Why:** render settings were spread over ten floating windows, so tweaking a pass meant hunting for its window. Render targets could only be inspected per pass, by hand.

## Goals
- Docked layout like the reference editor: Scene Outliner above Asset Browser on the left, Viewport in the middle, tabs below it (Output Log, Profiler, Frame, Debug), Properties and Rendering as tabs on the right. Toolbar under the menu, status bar at the bottom.
- Neutral dark greys like the reference, with Wild's own teal as the only accent.
- **Rendering tab:** every pass is a collapsible section, GI probe controls included. One search box filters down to individual settings: a section name match shows the whole section, a setting match shows only the matching rows, sections without a match disappear.
- **Frame tab:** live thumbnails of every render graph texture (name, size, format), found automatically. Clicking one shows it large in the viewport, with channel, exposure/range, mip and slice controls. Depth is remapped to be readable; cubemaps, arrays and 3D textures work.
- **Outliner names:** entities are named after their glTF node or mesh, falling back to material and model name. Generic names such as `Object_4` lose to a meaningful one.
- Remove the two placeholder windows (Ocean Rendering, Volumetrics) and the two dead checkboxes (Wireframe, Show Normals).
- Saved layouts reset once so the new one appears.

## Non-goals
Play/pause, hiding entities, a custom title bar, capturing a texture after each pass (the Frame tab shows end-of-frame contents).

## Approaches
1. **Extend the existing ImGui panels (chosen).** Keeps docking, undo and all panel code.
2. Restyle only. Settings would stay scattered.
3. A separate editor application like the reference. A rewrite.
