# MicChain UI redesign: implementation plan

Source design: Figma `il4u6Yw1KAYhuq27dQYmeY`, frame `MicChain` (node `4511:2124`).
https://www.figma.com/design/il4u6Yw1KAYhuq27dQYmeY/Untitled?node-id=4511-2124

This document is for the agent implementing the redesign. It covers the screens, the elements, every element's states (from Figma or defined here when Figma has none), where the existing features go, and what code and tests change.

- Full-screen references: `docs/redesign/screenshots/*.png` (1x, 826×720)
- Element crops: `docs/redesign/screenshots/elements/*.png` (2x for sidebar items, 1x for panels)
- Icons exported from Figma: `docs/redesign/assets/*.svg`

> Scope: visual and layout redesign of the main window only. Engine, DSP, persistence, menu bar (`StatusItem`), plugin editor windows and the plugin scanner are unchanged, apart from the small engine additions listed in §6.

---

## 1. What changes, in one picture

| Today | New design |
|---|---|
| Two-row header with all pickers, horizontal chain row, inspector underneath | Fixed **left sidebar** (vertical chain, Input on top, Output at the bottom) + **right body** (the editor for the selected item) |
| `+` button between every pair of tiles | One **"+ Add Chain"** button opens an "Add Chain" panel in the body; the new node is **appended** at the end of the chain |
| Dark theme | Light grey-green theme, Inter font, orange accent |
| Header A/B button | **"Processing is on"** checkbox in the sidebar (unchecked = raw mic) |
| Header pickers | Moved into the Input and Output panels (§4) |

![Home](screenshots/01-home.png)

---

## 2. Design tokens

There are no Figma variables, so these values come from the layers. Put them in one place, e.g. `src/ui/Theme.h`, a `micchain::theme` namespace with `constexpr juce::uint32` colours, plus a custom `LookAndFeel_V4` (`src/ui/MicChainLookAndFeel.{h,cpp}`) set as the default look and feel in `Main.cpp`.

### Colours

| Token | Value | Used for |
|---|---|---|
| `surface` | `#B6BFC1` | window/body background, tiles, popup menus |
| `ink` | `#253122` | all text, borders, icons, meter tracks, slider fill |
| `sidebar` | `#253122` @ 25% over `surface` (≈ `#929C99`) | sidebar background |
| `accent` | `#F15A30` | "+ Add Chain" fill, slider thumb |
| `danger` | `#FF0000` (`juce::Colours::red`, as today) | over-budget latency, error and warning text, missing-plugin name, Output tile warning stroke |
| `select` | `#F8ED43` | selected tile: 2 px inner stroke + `#F8ED43` @ 25% fill |
| `meterIn` | `#F8ED43` | input level bar |
| `meterOut` | `#F48067` | output level bar |
| `meterGr` | `#00908A` | gain-reduction bar |
| `watermark` | `#253122` @ 25% | "MicChain" watermark, "MicChain:" title prefix |
| `sliderTrack` | `#253122` @ 50% | unfilled part of the slider track |
| `hover` | `#253122` @ 10% | hover background (defined here, not in Figma) |
| `pressed` | `#253122` @ 20% | pressed background (defined here, not in Figma) |

### Effects

| Name | Value | Where |
|---|---|---|
| tile shadow | `0 2 4 #000000 @25%` | chain node tiles only (Input/Output tiles are flat) |
| CTA shadow | `2 4 4 #253122 @25%` | "+ Add Chain" |
| body inset | inner shadow `0 0 4 #253122`, radius 4 | right body panel |
| sidebar edge | `2 0 4 #253122 @50%` | sidebar right edge (visible in the Add Chain frame; use it on every screen) |
| radius | 4 px | tiles, buttons, dropdowns, value boxes |

### Typography

Font: **Inter**, Regular and Bold. Bundle `Inter-Regular.ttf` and `Inter-Bold.ttf` (SIL OFL, from github.com/rsms/inter) with `juce_add_binary_data` and return them from `LookAndFeel::getTypefaceForFont`. Add the OFL text next to the fonts.

| Style | Size / weight | Examples |
|---|---|---|
| body | 12 Regular | values, "Processing is on", dropdown text |
| label | 12 Bold | node names, "Input:", "Latency:", parameter labels, list items |
| cta | 16 Bold | "+ Add Chain" |
| title | 24 Bold | "MicChain: Compressor" |
| watermark | 48 Bold | Home body |

Mixed-weight strings such as "**Input:** Test mic" are a bold key followed by a regular value. Draw them as two runs, for example with `juce::AttributedString`.

---

## 3. Window layout

- Default size **826 × 720**. The design frame is clipped at 826, which is also the narrowest width at which the parameter rows fit, so set the **minimum to 826 × 560**. The window is resizable. The body grows horizontally (slider tracks stretch) and the sidebar's chain list grows vertically.
- Native title bar, as today.
- **Sidebar**: x 0, width **320** (fixed), full height. Content is inset 16 px left and right (content width 288).
- **Body**: from x 320 to the right edge, full height, 12 px content padding.

Sidebar, top to bottom (y values for a 720 px window):

| Element | y | h | Anchor |
|---|---|---|---|
| Input tile | 8 | 64 | top |
| Processing checkbox (left) + Presets dropdown (right, w 108) | 80 | 18 | top |
| Chain list (scrolls) | 110 | to 16 px above "+ Add Chain" | fills |
| "+ Add Chain" | 560 | 46 | bottom: 114 px above the bottom edge |
| Output tile | 624 | 64 | bottom: 32 px above the bottom edge |
| Footer "Latency: … / CPU: …" | 696 | 15 | bottom: 9 px above the bottom edge |

Chain node tiles are 64 px tall with a 16 px gap (80 px pitch). The chain list is a vertical `juce::Viewport` with only the vertical scrollbar, which appears only on overflow.

---

## 4. Screens (body content)

The body always shows exactly one of these. Selecting a sidebar item switches the body. The selected tile gets the `select` highlight, and only one item can be selected at a time.

| # | Screen | Shown when | Figma |
|---|---|---|---|
| 4.1 | Home | nothing selected (startup; selected node removed) | `4504:1952` |
| 4.2 | Input | Input tile clicked | `4512:2292` |
| 4.3 | External plugin | hosted-plugin tile clicked | `4512:2455` |
| 4.4 | Built-in node | Gain / Noise Gate / EQ / Compressor / Limiter / De-esser / Pitch Shift tile clicked | `4512:2604` |
| 4.5 | Output | Output tile clicked | `4512:2753` |
| 4.6 | Add Chain | "+ Add Chain" clicked | `4511:2125` |
| 4.7 | Missing plugin | placeholder ("Missing: …") tile clicked | not in Figma, defined here |

### Common title

`MicChain:` (24 Bold, `watermark` colour) followed by a space and the **screen name** (24 Bold, `ink`), at body (12, 12). Screen names: `Input`, `Output`, `Add Chain`, or the node's display name (`registry.displayName(typeId)`, for plugins the plugin name). The first row starts at y 62. Rows have a **28 px pitch** and are 20 px tall.

### Row layouts

- **Label column**: x 12, 12 Bold, ~110 px wide. Text is `param name (units)`, as `Inspector` builds it today.
- **Control column**: from x 128 to the right edge minus 12.
- **Slider row** (float param):

  ![slider row](screenshots/elements/param-slider-row.png)

  The track is 8 px thick with round caps. Filled part (min → value) is `ink`, the rest `sliderTrack`. Thumb: 16 px `accent` circle. Value box: 65×20, 1 px `ink` border, radius 4, 12 Bold, right-aligned, 12 px gap from the track. The value box stays editable (JUCE slider text box). Number format as today (e.g. `-20.0`, `4.00`).
- **Dropdown row** (choice param, device pickers):

  ![choice row](screenshots/elements/param-choice-row.png)

  18 px tall, 1 px `ink` border, radius 4, 12 Regular text with 4 px left padding. At the right: a 1 px vertical divider, 2 px gap, 16 px chevron (`assets/dropdown-divider.svg`, `assets/dropdown-chevron.svg`). It spans the whole control column.
- **Checkbox row** (bool param, e.g. Gain "Invert", EQ "Band n On"; **not in Figma**): the 16 px checkbox icon (`assets/checkbox-on.svg` / `checkbox-off.svg`) in the control column, label in the label column. Same as the sidebar checkbox.

### 4.1 Home

![Home body](screenshots/elements/body-empty.png)

Empty body with the centred "MicChain" watermark (48 Bold, `watermark`). No title.

### 4.2 Input

![Input panel](screenshots/elements/panel-input.png)

| Row | Control | Wiring |
|---|---|---|
| Microphone | dropdown over `micCandidates(devices, sinkUid)` | `onMicChanged(uid)`, existing `Inspector::showMic` logic |
| Listening Mode | dropdown with 3 items | `onListenModeChanged(mode)`, existing `HeaderBar::listenPicker` logic |
| *(note)* | 12 Regular `danger` text, only when status starts with `Error:` | `statusText` |

**Listening Mode item labels.** The closed dropdown shows the live status. The design shows "Auto: waiting for an app to use BlackHole", which is today's `autoWaiting` string. Item labels are rebuilt on every model refresh, without firing `onChange`, like `fillBox` does today:

| Item | Label when it is the current mode | Label otherwise |
|---|---|---|
| Off | `Off: microphone released` | `Off` |
| On | `On: running` (or `On: ` + status if it is not "Running") | `On` |
| Auto (available) | `statusText` as-is: `Auto: waiting for an app to use BlackHole` / `Auto: running (used by …)` | `Auto` |
| Auto (unavailable, `autoAvailable == false`) | `Auto: needs a virtual output like BlackHole, running as On` | item **disabled**: `Auto (needs a virtual output)` |

The tooltip on the dropdown stays as today's `listenTip`.

### 4.3 External plugin (hosted AU/VST3)

![Plugin panel](screenshots/elements/panel-plugin.png)

Title plus one line at y 62: **"External plugin. Plugin's setting will open in new window."** (12 Bold). Selecting the tile also opens the plugin editor window (`PluginEditorManager::open`, as today). Clicking the tile or its edit button again re-opens or raises the window.
If `editors.open(id)` returns false (the plugin has no GUI), show screen 4.4 with the plugin's parameters instead (today's fallback).

### 4.4 Built-in node

![Compressor panel](screenshots/elements/panel-builtin-node.png)

This is the generic `Inspector` restyled: one row per parameter in declaration order, with slider/dropdown/checkbox rows as above. The rows scroll vertically when they overflow and the title stays fixed (keep the `Viewport`).
**EQ (not in Figma):** keep `EqCurveEditor` between the title and the rows (height `min(220, body/2)`, as today), restyled: background `#253122` @ 10%, radius 4; grid lines `ink` @ 15%; 0 dB line `ink` @ 40%; response curve `ink` 2 px; band handles 12 px `accent` circles, the dragged handle `select` with a 1 px `ink` outline.

### 4.5 Output

![Output panel](screenshots/elements/panel-output.png)

| Row | Control | In Figma? | Wiring |
|---|---|---|---|
| Output | dropdown over `sinkCandidates` (Bluetooth suffixed) | yes | `onSinkChanged` |
| Channels | dropdown of channel pairs (`fillChannelPicker`) | **no, added** | `onSinkChannelChanged` |
| Testing output | dropdown: `None` + monitor devices (today's `monitorPicker`) | yes, "Testing output" = headphone monitor | `onMonitorChanged` |
| Testing level | slider −60…0 dB, value `"-24 dB"` | **no, added**; visible only when Testing output ≠ None | `onMonitorGainChanged` |
| Buffer size | dropdown `64` / `128` | **no, added** | `onBufferSizeChanged` |
| *(note)* | 12 Regular `danger`, multi-line, hidden when empty | **no, added** | `setOutputNote` (sink warnings, Auto note) |

### 4.6 Add Chain

![Add Chain panel](screenshots/elements/panel-add-chain.png)

- Built-in list: one outlined button per registry built-in, in registry order (`+ Gain`, `+ Noise Gate`, `+ Compressor`, `+ Limiter`, `+ EQ`, `+ De-esser`, `+ Pitch Shift`). Button: 172×23, 1 px `ink` border, radius 4, text `"+ " + displayName`, 12 Bold, 8 px left padding, **31 px pitch**, x 12, starting at y 65.
- "Plugins" heading (12 Bold), 12 px below the last built-in.
- One manufacturer group per `buildPluginMenuModel()` entry: a disclosure row (12 Regular, x 20, chevron ⌄ when expanded, › when collapsed). Expanded groups list their plugins as the same outlined buttons, indented to x 24, 31 px pitch. Groups start **collapsed**, clicking the row toggles them, and the state is kept for the session. The empty-manufacturer group is labelled **"Other"** (today it is "Unknown").
- **Click an item**: `controller.insert(controller.size(), typeId)` (append before Output), then select the new tile and show its screen (plugins also open their editor window).

States not in Figma:

| State | Look |
|---|---|
| No plugins known (never scanned / none found) | Under "Plugins": `No plugins found.` (12 Regular), then a **Scan Plugins** outlined button (same style as list items) |
| Plugins known | A small outlined **Rescan** button (w 64) on the same line as the "Plugins" heading, right of it |
| Scanning | The Scan/Rescan button is busy (50% opacity, no shadow or hover, a press does nothing; it keeps the keyboard focus) and its text is `PluginScanJob::onStatus` text (e.g. "Scanning 3/40…"). The list refreshes when the scan ends; the final status goes to the button tooltip, as today |

### 4.7 Missing plugin (not in Figma)

Title `MicChain: Missing: <plugin name>`, then (12 Bold) `This plugin could not be loaded.` and (12 Regular, `danger`) `PlaceholderNode::reason()`. Below that, 12 Regular: `Reinstall the plugin, or remove this node. Its saved state is kept.`

---

## 5. Sidebar elements and their states

✅ = present in Figma, ➕ = defined here (not in Figma).

### 5.1 Input tile (`Node - Input`)

| Default ✅ | Selected ✅ |
|---|---|
| ![](screenshots/elements/input-tile.png) | ![](screenshots/elements/input-tile-selected.png) |

Layout (tile-relative): bg `surface`, radius 4, **no shadow**. Line 1 at (8, 4): **Input:** + mic name. Line 2 at (8, 23): **Listening:** + `Off`/`On`/`Auto`. One `meterIn` bar at (8, 46), 164×8. Edit column: x 260, w 28, `assets/edit.svg` (24 px) centred vertically.

| State | Spec |
|---|---|
| Default ✅ | as above |
| Selected ✅ | `select` @ 25% fill + 2 px `select` inner stroke over the whole tile |
| Hover ➕ | cursor = pointing hand; edit column bg `hover` |
| No microphone ➕ | line 1 `Input: No microphone`; meter empty |
| Listening Off ➕ | `Listening: Off`; meter empty (mic is released) |
| Error ➕ | line 2 value in `danger`: `Listening: Error`; tooltip = full status |
| Long device name ➕ | truncate with ellipsis before the edit column; tooltip = full name (today's behaviour) |

Click anywhere on the tile opens screen 4.2. There is no drag, remove or enable on this tile.

### 5.2 "Processing is on" checkbox

![](screenshots/elements/processing-presets-row.png)

16 px checkbox icon + 12 Regular label, at (16, 81). Inverse of A/B raw compare: **checked = processed** (`engine.setRawCompare(false)`).

| State | Spec |
|---|---|
| Checked ✅ | label `Processing is on` |
| Unchecked ➕ | `checkbox-off.svg`, label `Processing is off (raw mic)` |
| Hover ➕ | icon bg `hover` |

The `R` shortcut toggles it (today's `handleShortcut`). Tray "Compare" changes must show up here on the next model refresh (they already flow through `Model::rawCompare`). Accessible title: "Process microphone (R toggles raw compare)".

### 5.3 Presets dropdown

Same visual as the dropdown row, 108×18, label `Presets`. A click opens today's preset `PopupMenu` (preset list with a tick on the current one, separator, `Save as...`, `Delete current`), anchored to the control.

| State | Spec |
|---|---|
| Default ✅ | as shown |
| Hover ➕ | bg `hover` |
| Open ➕ | bg `pressed` while the menu is shown |
| Disabled ➕ | 50% opacity, no click (`MainWindow::setPresetsEnabled(false)`) |

### 5.4 Chain node tile (`Node`)

| Default ✅ | With gain reduction ✅ | Bypassed ✅ |
|---|---|---|
| ![](screenshots/elements/node-tile-default.png) | ![](screenshots/elements/node-tile-gain-reduction.png) | ![](screenshots/elements/node-tile-bypassed.png) |

| Selected ✅ | Selected + bypassed ✅ |
|---|---|
| ![](screenshots/elements/node-tile-selected.png) | ![](screenshots/elements/node-tile-selected-bypassed.png) |

Layout (tile-relative, 288×64): bg `surface`, radius 4, tile shadow.

| Part | Position | Spec |
|---|---|---|
| Drag handle | x 0, w 28, full height | `ink` @ 5% bg, 2×3 dots `ink` @ 50% (`assets/drag-handle.svg`) |
| Name | (32, 4) | 12 Bold, ellipsis before x 236 |
| Meters | (32, 23), w 164 | 3 bars, 8 px thick, round caps, y 23 / 37 / 50: **in** (`meterIn`), **out** (`meterOut`), **gain reduction** (`meterGr`), each over an `ink` track. Fill = `inputLevel()` / `outputLevel()` / `gainReductionLevel()` × width. Nodes without gain reduction show only the empty third track |
| Remove | (240, 4), 16 px | `assets/remove.svg` (trash) |
| Enabled | (240, 24), 16 px | `checkbox-on/off.svg`; **checked = not bypassed** |
| Edit | x 260, w 28, full height | `surface` bg with right corners rounded, `edit.svg` 24 px at (262, 21) |

| State | Spec |
|---|---|
| Default ✅ | as above |
| Bypassed ✅ | everything at **50% opacity**, checkbox unchecked. The tile is still selectable, editable, removable and draggable |
| Selected ✅ | `select` overlay (as for Input), drawn above the content |
| Selected + bypassed ✅ | both: content at 50%, overlay at full strength |
| Hover ➕ | cursor pointing hand over the body; edit column bg `hover` |
| Icon hover / pressed ➕ | remove/enabled icon: 2 px-padded rounded bg `hover` / `pressed` |
| Dragging ➕ | starts **only from the drag handle** (cursor `DraggingHandCursor` over the handle). The tile follows the pointer vertically, clamped to the list, drawn on top with a stronger shadow `0 4 8 #000 @35%`. Other tiles do not reflow until the drop. On drop: `controller.move(id, dropIndexForY(...))` |
| Missing plugin ➕ | name `Missing: <name>` in `danger`; meters empty; Enabled checkbox **disabled** (50%); Remove and Edit work; tooltip = `reason()` |
| Long name ➕ | ellipsis; tooltip = full name |

Click on the tile (anything except remove/enabled/handle) or on the edit column selects the tile and opens its screen (4.3 / 4.4 / 4.7). Remove deletes it with no confirmation (as today). If the removed node was selected, the body goes back to Home.
Accessible titles (keep today's pattern): `Remove <name>`, `Enable <name>`, `Edit <name>`, `Move <name> up`, `Move <name> down`, and `<name> (selected)` on the tile.

### 5.5 Chain list: empty state ➕

With no nodes, the list area shows `No processing nodes. Use + Add Chain to add one.` centred (12 Regular, `ink` @ 50%).

### 5.6 "+ Add Chain" button (`CTA - Add`)

![](screenshots/elements/add-chain-button.png)

288×46, `accent` fill, radius 4, CTA shadow, text `+ Add Chain` 16 Bold `ink`, centred.

| State | Spec |
|---|---|
| Default ✅ | as shown |
| Active (Add Chain screen open) ✅ | same as default (Figma shows no difference); no tile is selected |
| Hover ➕ | fill `accent` brightened 10% |
| Pressed ➕ | fill `accent` darkened 10%, no shadow |

Keep the "Add Chain" copy, as in the design (it adds a node to the chain).

### 5.7 Output tile (`Node - Output`)

| Default ✅ | Selected ✅ |
|---|---|
| ![](screenshots/elements/output-tile.png) | ![](screenshots/elements/output-tile-selected.png) |

Like the Input tile, but with one line (**Output:** + device name, at (8, 4)) and one `meterOut` bar at (8, 23), 164×8.

| State | Spec |
|---|---|
| Default ✅ / Selected ✅ | as Input |
| No output ➕ | `Output: No output`, meter empty |
| Warning ➕ | when the output note (§4.5) is non-empty: 1 px `danger` inner stroke, tooltip = note text |
| Processing off ➕ | meter still shows the real output level (raw mic) |

### 5.8 Footer

![](screenshots/elements/footer.png)

Left: **Latency:** `5.8ms`. Right-aligned: **CPU:** `2.8%`. Both 12, bold key and regular value, as in the design: no space before the unit, 1 decimal.

| State | Spec |
|---|---|
| Normal ✅ | `ink` |
| Over budget ➕ | latency value in `danger` red (same as today) when `LatencyInputs::overBudget()` |
| Tooltip ➕ | today's latency breakdown string, on the latency text |

---

## 6. Popups, dialogs, global

- **Dropdown lists and PopupMenus** ➕: bg `surface`, 1 px `ink` border, radius 4, text 12 Regular `ink`, highlighted row `hover`, disabled items `ink` @ 40%, ticks `ink`. Set this through `LookAndFeel_V4` colour IDs plus `getPopupMenuFont`.
- **AlertWindows** (Save preset, Overwrite/Delete confirm, invalid name) ➕: bg `surface`, text `ink`, buttons styled like the Add Chain list items. The text editor gets a 1 px `ink` border.
- **Tooltips** ➕: bg `ink`, text `surface`, 12 Regular.
- **Scrollbars** ➕: thumb `ink` @ 30%, no track.
- **Keyboard**: `R` (processing toggle) stays. Nothing new.
- **Menu bar item**: unchanged.

---

## 7. Where every current feature goes (nothing is removed)

| Feature today | New home |
|---|---|
| Listen mode picker (header) | Input screen, "Listening Mode"; value on the Input tile |
| Status text (header) | Listening Mode label (§4.2), Input tile tooltip, Error note |
| Output device + channel pair (header + Output inspector) | Output screen: Output, Channels |
| Mic picker (header + Mic inspector) | Input screen: Microphone |
| Monitor device + level | Output screen: Testing output, Testing level |
| Buffer size | Output screen: Buffer size |
| Latency + tooltip, CPU | Sidebar footer |
| A/B button + `R` | "Processing is on" checkbox + `R` |
| Scan Plugins | Add Chain screen, Plugins section |
| Presets button | Sidebar Presets dropdown |
| `+` between tiles | "+ Add Chain" (append) + drag to reorder |
| Bypass toggle / × remove | Enabled checkbox / trash icon |
| Output warnings note | Output screen note + Output tile warning stroke |
| Missing-plugin placeholder | Missing tile state + screen 4.7 |

---

## 8. Code changes (guidance)

Keep the current architecture: Main.cpp builds a `HeaderBar::Model` in `pollModel` about 4 times a second, and views push user actions out through `std::function` callbacks. Do not change engine or persistence behaviour.

| Area | Change |
|---|---|
| `src/ui/Theme.h`, `src/ui/MicChainLookAndFeel.{h,cpp}` (new) | tokens, fonts, combo/slider/toggle/popup/alert drawing |
| `CMakeLists.txt` | add the new sources; `juce_add_binary_data` for the Inter TTFs and the SVG icons (or draw the icons with `juce::Path`, they are simple) |
| `src/ui/HeaderBar.*` | the component is no longer shown. Keep `Model`, `pollModel`, `refresh()` and the 4 Hz timer as the app's model hub, and move its controls into the new views. The free helpers (`formatLatency`, `formatCpu`, `micCandidates`, `fillDevicePicker`, `fillChannelPicker`) stay. Change the latency/CPU strings to `5.8ms` / `2.8%` (the key is drawn separately). Splitting into a `Sidebar` component and a non-visual model owner is fine if it stays small |
| `src/ui/NodeCanvas.*` | becomes the vertical sidebar chain (Input tile, list viewport, Add button, Output tile). Remove the plus buttons, `buildAddMenu`/`insertFromMenu` (replaced by the Add Chain screen), `contentWidth`/`fitToViewport`. Replace `dropIndexForX` with **`dropIndexForY`** (same rule on centre Y). Rename "Unknown" to **"Other"** in `buildPluginMenuModel` |
| `src/ui/NodeTile.*` | new paint/layout per §5.4/§5.1/§5.7; drag from the handle only, vertical; bypass/remove become icon buttons (keep componentIDs `bypass` / `remove`, but the bypass control now shows **enabled** = `!bypassed`); add an edit button; meters for fixed tiles (below) |
| `src/ui/Inspector.*` | restyle; title becomes `MicChain: <name>` (a two-run label); add the Listening Mode row (Input), Channels/Testing output/Testing level/Buffer size rows (Output); add a plugin message mode (4.3), a missing mode (4.7), Home (no selection) and an Add Chain mode, or a separate `AddChainPanel` component swapped into the body |
| `src/app/MainWindow.*` | layout: sidebar 320 + body; size 826×720, min 826×560; wire the moved callbacks; Add item → insert at end + select; removing the selected entry → Home |
| `src/engine/Engine.*` | **add `Meter inputMeter, outputMeter`** updated in the audio callback (mic block before the chain, final block after the chain/raw compare). These are atomics only, with no allocation: follow `Meter::update`, which is RT-safe. Input/Output tiles read them |
| `src/app/Main.cpp` | set the LookAndFeel; status/notes already flow through the model. Expose `autoAvailable`/`listenMode` to the Input panel the same way |

### Tests to update / add (Catch2, `scripts/test.sh`)

- `NodeCanvasTests.cpp`: drop the plus-button and horizontal-viewport cases; `dropIndexForX` → `dropIndexForY`; "Other" group label; selection and removal → Home.
- `InspectorTests.cpp`: titles `MicChain: <name>` / `MicChain: Input` / `MicChain: Output`; new Output rows fire their callbacks and `setOutputModel` fires none; Testing level hidden when monitor = None.
- `HeaderBarTests.cpp`: new latency/CPU strings; Listening Mode item labels for each mode and for Auto unavailable (pure helper, e.g. `listenItemLabels(mode, status, autoAvailable)`).
- `PluginUiTests.cpp`: plugin tile opens the editor and shows the plugin message; a plugin without a GUI falls back to parameters.
- New: the Add Chain screen appends to the end and selects the new entry; a missing tile disables Enabled; `Engine` input/output meters move under `ChainHarness` and stay allocation-free (`RtSafetyTests`).

### Acceptance checklist

1. Each of the six Figma screens can be reproduced side by side with `screenshots/0*.png` at 826×720 (same positions ±2 px, same colours and fonts).
2. Every ➕ state in §5 is reachable: bypass a node, select it, unplug the mic, set Listening Off, choose a real speaker output (warning), push latency over 10 ms (Limiter lookahead 3 ms + buffer 128), load a preset with a missing plugin, open Add Chain before any scan.
3. No feature from §7 is lost; `R` and the tray Compare still toggle processing.
4. `scripts/test.sh` passes.

---

## 9. Decisions taken (change them if you disagree)

1. Missing controls (channel pair, monitor level, buffer size, Scan Plugins, status, warnings) were **moved**, not dropped (§7).
2. "Testing output" is the existing headphone **monitor** device.
3. "+ Add Chain" **appends** at the end and selects the new node; reordering is drag only.
4. "Processing is on" is the inverse of A/B raw compare.
5. Plugin manufacturer groups start collapsed; the empty-manufacturer group is called "Other".
6. Inter is bundled rather than using the system font.
7. Minimum window width is 826, the clipped width of the design frame.
