# Interaction defaults v1

Status: accepted decisions (owner, 2026-12-05; scrolling rows 2026-12-06); implementation is tracked per issue below and most
rows are not implemented yet. Decision records: [ADR-090](../../decisions/ADR-090-no-imperative-animation-apis.md),
[ADR-091](../../decisions/ADR-091-in-app-drag-and-drop.md). Issues: #1325 (this spec), #1326, #1327, #1328, #1324.

## 1. Principle

Tessera defines its own default interaction behavior, and it is the same on every platform. It does
not copy each operating system. The OS is consulted only where the platform owns the capability
(section 2). A platform difference is a **named profile** an app opts into, never an accident of the
host.

## 2. Where the OS is consulted

| Capability | Source | Why |
|---|---|---|
| Text input method (IME), dead keys | OS | Only the OS knows the user's input method |
| Clipboard contents, file dialogs, external file drops | OS through the platform shell | The OS owns them |
| Accessibility tree delivery | OS bridges (UIA, AT-SPI, NSAccessibility) | Assistive technology reads the OS API |
| Reduced motion, text scale, color scheme | OS setting, read through the HAL into `MediaContext` | A user preference |
| Cursor shape availability, window chrome | OS | The platform draws them |
| Everything else in this document | Tessera | One behavior, testable on every platform |

## 3. Constants

One named table in code (`GestureConfig` and the text-selection settings), overridable through
runtime configuration, never read from the OS. Today `GestureConfig` holds `tap_slop` = 8 px and
`double_tap_ms` = 300 ms. This spec fixes the rule, not new numbers: any threshold in a row below
reads that table, and a change to a value is a change to the table and its test.

## 4. Text selection (static and editable)

- **Word and paragraph.** Double-click (or double-tap) selects a word, triple-click the paragraph
  (the enclosing block). Boundaries follow Unicode UAX #29 (word and grapheme) and UAX #14 (line
  break) and are identical on every platform; the OS word-break is not used. Click count and slop
  come from the table of section 3.
- **Select all (Ctrl+A, Cmd+A on macOS).** Decided 2026-12-05 (#1326):
  1. A focused editable field selects its own content.
  2. Otherwise the selectable text of the nearest **selection scope** ancestor.
  3. When no ancestor declares a scope, the whole window content.
  The way a scope is declared (a CSS value or property) is the open point of #1326 and is decided in
  that issue's slice, with the `user-select` rules of [text-editing-v1.md](text-editing-v1.md) section 6
  unchanged: `user-select: none` islands are skipped.
- **Range across `Text` nodes** inside one scope, in reading order, with a bounded size and a
  plain-text copy that puts a newline between blocks. The controller refuses a range across scopes.
- **Selection paint and handles**: `::selection` (#1306), and touch handles for static text as for
  fields (G-02 in text-editing-v1.md).

## 5. Context menu

Decided 2026-12-05 (#1327): the default menu is **drawn by Tessera on the overlay layer**, identical
on every platform, themed, operable by keyboard and screen reader, and replaceable.

- Items: Copy, Cut, Paste, Select All, Undo, Redo. Enabled state follows the selection, the
  clipboard and the field (secure fields offer no Copy or Cut; read-only fields offer Copy and
  Select All).
- Triggers: secondary button, Shift+F10, the Menu key, and long-press on touch (the arena decides
  between the menu and the selection handles).
- `onContextMenu` on `View` and `Text` carries the position and whether the trigger was the keyboard;
  `preventDefault` suppresses the default menu; the `ContextMenu` library component builds app menus.
- It depends on the overlay work (#1210, #305). Destructive items confirm
  ([platform-shell-v1.md](platform-shell-v1.md) section 4).

## 6. Gesture and pointer props

Open design item #1328, not a rejection (see [react-compat.md](jsx-intrinsics-v1/react-compat.md)):
`onDoubleClick`, `onLongPress`, `onWheel` on ordinary elements. `onWheel` landed (payload
`WheelEvent`, [common-and-events.md](jsx-intrinsics-v1/common-and-events.md) section 2); the two
gesture props remain open. The recognizers exist
([scroll-and-gestures-v1.md](scroll-and-gestures-v1.md) section 5); the work is the names, the
payloads and the click-synthesis rule when a double-click handler is present. Drag is ADR-091.

## 7. Scrolling and overscroll

Decided 2026-12-06 (owner, #1325, #1274, #1280). Input is classified by **kind**, not by operating
system. The HAL normalizes every wheel event to one of two kinds, and a device that cannot say is
treated as `notch`:

| Kind | Source | Examples |
|---|---|---|
| `notch` | discrete steps | a mouse wheel; line-mode wheel events |
| `continuous` | a stream of small deltas | a precision touchpad (trackpad), touch drag, pen drag |

Every constant below is a named entry of the table of section 3 (`GestureConfig`), overridable
through runtime configuration, never read from the OS. A row without a test is **not implemented**.

### 7.1 Overscroll

- One Tessera profile on every platform. The default effect is `stretch` for **touch, pen and
  trackpad** (every continuous input) and `none` for a notched wheel. The `platform` request of
  [animation-v1.md](animation-v1.md) section 7 is an explicit opt-in, never the default.
- Shape, resistance and spring are the normative values of animation-v1 section 7
  (`max_stretch_ratio` 0.12, `max_stretch_px` 64, stiffness 220, damping 26, `visual = max * raw /
  (raw + max)`). This section adds only which input uses them.
- A trackpad pushes the edge through the same resistance as a drag. The OS inertia events that follow
  a lift are accepted as they arrive (Tessera adds no inertia of its own); when no wheel event has
  arrived for `pad_release_ms` = 90 ms the spring returns to zero.
- Override: `overscroll-effect` and `overscroll-behavior` per container. Reduced motion turns every
  effect off.
- **Not verified on hardware**: the trackpad row was chosen by rule (the same behavior as touch on
  every platform), not by feel. Check it on a machine with a precision touchpad and change only the
  table entry if it feels wrong.

### 7.2 Wheel (`notch`)

Implemented (#1274): `apply_wheel_scroll_smooth`, enabled by `AppHost::attach_input_router` (a headless
router stays immediate). The HAL does not carry a separate wheel kind yet, so a delta whose non-zero
components are whole notches is `notch` and anything fractional is `continuous`
(`is_notch_wheel`). Keyboard scrolling is **not implemented** (no engine path moves a container on
an arrow or Page key yet); the rule below is the target.

| Row | Tessera default | Override |
|---|---|---|
| Step | `wheel_step_px` = 40 logical px per notch (today's `kPixelsPerWheelUnit`; provisional, tuned on a desktop) | runtime config |
| Smoothing | on: each notch adds one step to a clamped target; the offset approaches it exponentially, `wheel_smooth_tau_ms` = 60, and the move ends within `wheel_smooth_cap_ms` = 300 of the last notch | `wheel_smoothing` = false in runtime config |
| Retarget | a notch during a move extends the target without a jump | none |
| Reduced motion | jump to the target | none |
| Overscroll | none (7.1) | none |

`continuous` wheel deltas are applied 1:1 and are never smoothed again. `scroll-behavior` keeps its CSS
meaning (programmatic scroll and navigation only) and does not change wheel or keyboard scrolling.
Keyboard: arrow keys move one `wheel_step_px`, Page Up and Page Down move 90% of the viewport, Home
and End jump to the edge, all with the same smoothing as a notch. The smoothing is driven by the
frame loop and the loop idles at rest.

### 7.3 Fling (touch and pen)

- Release velocity is taken from the pointer samples of the last `fling_window_ms` = 100 ms, and is 0
  when the newest sample is older than 80 ms.
- It is clamped to `fling_max_px_s` = 8000 and decays as `v *= 0.998 ^ dt_ms` (time constant about
  0.5 s), the same curve on every platform. The fling stops below `fling_min_px_s` = 20.
- A fling that reaches an edge hands `min(20% of v, 1500 px/s)` to the overscroll spring (7.1) and
  stops; with `none` or reduced motion it just stops.
- A new pointer down cancels a fling without a jump. A drag below the slop of section 3 is a tap.

### 7.4 Scrollbar

Implemented (#1274) for mouse and pen: `scrollbar.hpp` (geometry, show, hold, fade), the thumb paint
(`paint_scrollbar.cpp`) and the router's hover, drag and paging (`input_dispatch_scrollbar.cpp`).
Touch scrolls by dragging the content and never meets the track.

- Painted by the engine as an **overlay** (it does not take layout space unless `scrollbar-gutter:
  stable`): a thumb 8 px wide with a 24 px hit target, a minimum thumb length of 24 px, never
  stretched by overscroll.
- Thumb length and position come from the **logical** content length. A virtualized list reports its
  logical length, not the realized rows (ADR-087).
- Visibility: the thumb appears on scroll, when the pointer is over the container, and while it is
  dragged; it stays `scrollbar_hold_ms` = 800 ms after the last activity, then fades out over
  `scrollbar_fade_ms` = 150 ms. After the fade the window returns to zero presents. Today the host keeps the loop awake (a frame
  with no damage presents nothing) while a thumb is shown; making the hold a timer wake source
  (`TimerQueue`) instead of a per-frame tick is a follow-up of #1274. Reduced motion hides it with no fade.
- Interaction: drag the thumb (pointer capture); a click on the track moves one page (90% of the
  viewport); no thumb and no hit target when the content fits.
- Style: `scrollbar-gutter` is implemented; `scrollbar-width` and `scrollbar-color` are part of #1311.
  The library `ScrollableArea` (#1280) adds parts and tokens on top of this engine behavior.

### 7.5 Tests

Implemented (#1274): `scroll_wheel_smooth` (classification, one-notch easing, accumulation, the 0.3 s
cap, reduced motion, chaining against the target, the router switch), `scrollbar` (geometry,
hold-then-fade timeline, pointer pin, reduced motion, the painted thumb) and `scrollbar_pointer`
(hover pin, thumb drag with capture, track click paging, hidden thumb, touch and other buttons).

**Not implemented yet:** fling decay and edge hand-off (7.3), the stretch paint and the trackpad
release after 90 ms (7.1), keyboard scrolling (7.2), and a golden for a visible thumb and a
stretched edge ([#1312](https://github.com/thnak/Tessera/issues/1312) format).

### 7.6 Not decided here

Focus ring, press and hover feedback, caret width and blink (#1273), undo and redo scope.

## 8. How a row is added

Every behavior in this spec has: the Tessera default, what an app overrides (CSS property, prop or
hook), the OS inputs if any (section 2), and the test that proves it. A row without a test is marked
**not implemented**.
