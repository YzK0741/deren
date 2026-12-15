# Editor UI spec: layout and style

> Historical document: the in-repo editor described here has been removed; paths under `source/editor/`
> no longer exist in this repository.

The single source of truth for every size, colour and state in the editor's own UI.
A screen may only reference a value in this table or in `source/editor/ui/ui_style.cs`;
a screen that picks its own number is a defect.

Every row names where the reference defines it. Unreal Engine sources are under
`D:\UnrealEngine-5.8.2-release`, Blender sources under `D:\blender\blender-5.2.5`.

## 1. Colour

Unreal Engine, `Engine\Source\Runtime\SlateCore\Private\Styling\StyleColors.cpp`,
`USlateThemeManager::InitializeDefaults` (lines 82 to 135). The dark theme is the only
palette this editor uses.

| Role | UE name | Value | deren token |
| --- | --- | --- | --- |
| Window / app background | Title and Background | `#151515` | `ui_theme.window` |
| Panel header strip | Header | `#2F2F2F` | `ui_theme.header` |
| Panel body | Panel | `#242424` | `ui_theme.panel` |
| Recessed well | Recessed | `#1A1A1A` | (unused yet) |
| Input field | Input | `#0F0F0F` | `ui_theme.input` |
| Input outline | InputOutline | `#383838` | `ui_theme.input_outline` |
| Divider / outline | DropdownOutline | `#4C4C4C` | `ui_theme.outline` |
| Pointer hover | Hover | `#575757` | `ui_theme.row_hover` |
| Secondary control | Secondary | `#383838` | `ui_theme.secondary` |
| Accent, selection, focus | Primary | `#0070E0` | `ui_theme.accent` |
| Accent hover | PrimaryHover | `#0E86FF` | `ui_theme.accent_border` |
| Accent pressed | PrimaryPress | `#0050A0` | `ui_theme.pressed` |
| Body text | Foreground | `#C0C0C0` | `ui_theme.text_bright` |
| Dim text | (Foreground at 70%) | `#8B8B8B` | `ui_theme.text_dim` |
| Header text | ForegroundHeader | `#C8C8C8` | (header uses text_bright) |
| Inactive selection | SelectInactive | `#40576F` | (unused yet) |
| Error | Error | `#EF3535` | `ui_theme.error` |

Viewport transform handles use Deren's X, Y and Z colors from the theme. A handle
under the pointer or in an active drag uses the selection highlight.

## 2. Type scale

| Role | Size | Source |
| --- | --- | --- |
| Body, buttons, rows, captions | 13 px | UE FCoreStyle NormalText, 10 pt at 96 dpi |
| Small text, column headers, hints | 12 px | UE SmallText, one step down |
| Heading, document title, dialog title | 14 px | UE Heading, one step up |
| Row text colour | `text_bright` | `FStyleColors::Foreground` |
| Dim label | `text_dim` | `FStyleColors::Foreground` at 70% |

Blender's grid confirms the scale: `UI_UNIT_Y = 20`, a widget row fits one unit and a
panel header is `PNL_HEADER = UI_UNIT_Y * 1.25 = 25`.

## 3. Vertical grid

| Element | Height | Source |
| --- | --- | --- |
| Icon-size unit | 20 | Blender `UI_UNIT_Y` |
| List row | 24 | UE row height 22 plus list padding |
| Row step | 26 | 24 + 2 gap |
| Panel header (caption) | 30 | Blender `PNL_HEADER` 25 raised for 13 px text |
| Dock tab strip | 26 | UE `FDockTabStyle`, `SetTabPadding(FMargin(5, 2, 5, 2))` |
| Toolbar strip | 34 | UE toolbar cells 26 plus 4 padding top and bottom |
| Group header | 26 | header text 13 plus `panel_inset` 4 twice |
| Status footer | 22 | UE status bar |

## 4. Horizontal grid

| Element | Value | Source |
| --- | --- | --- |
| Splitter thickness | 4 | UE `SSplitter`, a handle that only shows under the pointer |
| Button padding | 9 x 4 | UE `FButtonStyle` content padding plus theme inset |
| Button minimum height | 26 | UE button row |
| Button radius | 2 | Slate rounded box brush, small control |
| Panel radius | 4 | `StarshipCoreStyle`, rounded box brushes use 4 |
| Panel inset, group inset | 4, 8 | Slate `SBorder` padding, group box margin |
| Tab indicator | 2 | UE dock tab active indicator rule |
| Tree indent per level | 14 | Blender tree row indent |
| Check box | 12, border 1, radius 2 | UE `FCheckBoxStyle` |
| Slider track, thumb | 4, 8 | UE `FSliderStyle` |
| Scrollbar | 2 | UE thin scrollbar in dock tabs |

## 5. States

Every control carries four states and asks `ui_style.resolve(hovered, pressed, enabled)`:
normal, hovered, pressed, disabled. A control that paints a colour without going through
one of these is a defect.

- Button (primary): `accent` -> `accent_border` -> `pressed` -> `outline`.
- Button (secondary): `secondary` -> `row_hover` -> `pressed` -> `panel`.
- Tab: strip `header`, active tab keeps `header` with a `tab_indicator` rule in `accent`,
  hovered tab `row_hover`.
- Row: alternating `row_even` and `row_odd`, hovered `row_hover`, selected
  `row_selected` with `text_bright`.
- Field: `input` fill, `input_outline` border, focused border `accent` plus a 2 px rule.
- Separators and rules: 1 px `panel_border`, never a filled band.

## 6. Composition order (why text looks sharp)

The editor rasterizes FreeType glyphs at the device pixel size and snaps each run
to a single device-pixel baseline. A grayscale glyph atlas records coverage in alpha.
The editor shader uses the authored RGB tint and applies atlas coverage only to alpha,
following Slate's grayscale font path and Blender's text shader. The framebuffer
format determines whether the editor shader converts the tint from sRGB for blending.

At 150% DPI, an antialiased pixel on a flat panel must stay between the panel color
and its text tint. RmlUi continues to decode its own premultiplied input.

## 7. What the screens may not do

- No literal colour: only `ui_theme.*`.
- No literal size that has a row in this table: only `ui_style.*`.
- No per-screen widget drawing where `ui_controls` or `ui_table` already has the control.
- No new key strings for existing behaviour: hit keys are part of the selftest contract.

## 8. Workspace interaction

The status bar exposes Content and Output. A transient drawer overlays the viewport
and owns its input until it is dismissed. Pinning turns it into the third resizable
split, so it reduces the viewport's visible area. The per-project editor layout stores
the split shares, selected tab and pin state. Window > Reset Layout restores the
default placement and closes the drawer.

Outliner and Details have independent search fields. Details categories collapse
without changing the document. A search reveals matching fields regardless of
category collapse and preserves the same edit and undo handlers.

## 9. Viewport transforms

The widget projects world points into the same framebuffer space the editor uses
for viewport picking. Axis translation takes the nearest point on the axis to the
cursor ray. Rotation uses the signed angle between ray intersections on the ring's
plane. Scale edits one local axis. Projected handles keep a stable screen size.

The viewport captures a drag started on a handle. The scene receives live previews.
Mouse release commits one undo step; Escape and focus loss restore the starting
transform. World and Local use the scene axes and selected node axes respectively.
