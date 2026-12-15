#pragma once

// Glyphs from the Segoe MDL2 Assets / Segoe Fluent Icons system font, merged
// into the editor font atlas by LoadEditorFont. Icons are regular text and
// live in the same atlas texture as the letters, so they render identically
// in docked and floating windows. No image files involved.
//
// Codepoint reference:
// https://learn.microsoft.com/en-us/windows/apps/design/style/segoe-ui-symbol-font

#define WD_ICON_MOVE "\xEE\x9F\x82"   // U+E7C2 Move
#define WD_ICON_ROTATE "\xEE\x9E\xAD" // U+E7AD Rotate
#define WD_ICON_SCALE "\xEE\x9D\x80"  // U+E740 FullScreen (expand arrows)
#define WD_ICON_FOLDER "\xEE\xA2\xB7" // U+E8B7 Folder
#define WD_ICON_FILE "\xEE\xA2\xA5"   // U+E8A5 Document
#define WD_ICON_IMAGE "\xEE\xA2\xB9"  // U+E8B9 Picture
#define WD_ICON_MODEL "\xEE\x9E\xB8"  // U+E7B8 Package (3D model files)

#define WD_ICON_SAVE "\xEE\x9D\x8E" // U+E74E
#define WD_ICON_UNDO "\xEE\x9E\xA7" // U+E7A7
#define WD_ICON_REDO "\xEE\x9E\xA6" // U+E7A6
#define WD_ICON_REFRESH "\xEE\x9C\xAC" // U+E72C
#define WD_ICON_SETTINGS "\xEE\x9C\x93" // U+E713
#define WD_ICON_CAMERA "\xEE\x9C\xA2" // U+E722
#define WD_ICON_LIST "\xEE\xA3\xBD" // U+E8FD
#define WD_ICON_GRID "\xEF\x83\xA2" // U+F0E2
#define WD_ICON_SNAP "\xEE\xA0\x8A" // U+E80A
#define WD_ICON_CLOSE "\xEE\x9C\x91" // U+E711
#define WD_ICON_CHEVRON_RIGHT "\xEE\x9D\xAC" // U+E76C
#define WD_ICON_BACK "\xEE\x9C\xAB" // U+E72B
#define WD_ICON_FORWARD "\xEE\x9C\xAA" // U+E72A
#define WD_ICON_UP "\xEE\x9D\x8A" // U+E74A
#define WD_ICON_GLOBE "\xEE\xA4\x89" // U+E909
#define WD_ICON_LIGHT "\xEE\x9E\x93" // U+E793
#define WD_ICON_SUN "\xEE\x9C\x86" // U+E706
#define WD_ICON_INFO "\xEE\xA5\x86" // U+E946
#define WD_ICON_WARNING "\xEE\x9E\xBA" // U+E7BA
#define WD_ICON_ERROR "\xEE\x9E\x83" // U+E783
#define WD_ICON_CLEAR "\xEE\xA2\x94" // U+E894
#define WD_ICON_LAYERS "\xEE\xA0\x9E" // U+E81E
#define WD_ICON_DIAGNOSTICS "\xEE\xA7\x99" // U+E9D9
#define WD_ICON_TERMINAL "\xEE\x9D\x96" // U+E756
#define WD_ICON_SLIDERS "\xEE\xA7\xA9" // U+E9E9
#define WD_ICON_DOCK_LEFT "\xEE\xA4\x8C" // U+E90C
#define WD_ICON_DOCK_RIGHT "\xEE\xA4\x8D" // U+E90D
#define WD_ICON_DOCK_BOTTOM "\xEE\xA4\x8E" // U+E90E
#define WD_ICON_SCROLL_DOWN "\xEE\xA2\x96" // U+E896
#define WD_ICON_BUG "\xEE\xAF\xA8" // U+EBE8

namespace Wild
{
    bool EditorIconsLoaded();
} // namespace Wild
