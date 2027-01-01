# Interaction defaults v1

Status: accepted decisions (owner: selection and context menu 2026-12-05, scrolling 2026-12-06, focus ring,
hover and press, undo and redo 2026-12-30). Sections 4 to 7 are implemented except where a row says
otherwise; sections 8 to 10 say how the current code compares, including the gaps. Drag and drop is ADR-091
and #1324. Decision records: [ADR-090](../../decisions/ADR-090-no-imperative-animation-apis.md),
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
- **Static range lifetime (single node).** A press-and-drag over one static `Text` node selects
  its dragged bytes; the selection **persists after release until the next press** (or until it
  becomes unreadable: the node leaves the scene, goes hidden, becomes `user-select: none`, or
  its text shrinks past the range). Ctrl+C (Cmd+C on macOS) copies it when no editable field
  consumed the chord; an empty range copies nothing. Spanned text is not selectable in this
  slice: publishing a selection there would strip the span styling.
- **Select all (Ctrl+A, Cmd+A on macOS).** Decided 2026-12-05 (#1326):
  1. A focused editable field selects its own content.
  2. Otherwise the selectable text of the nearest **selection scope** ancestor.
  3. When no ancestor declares a scope, the whole window content.
  A scope is declared by `user-select: contain` on an element (implemented, #1326 slice 3b). The
  property is inherited, so descendants of a contain element store `contain` too; the scope for a
  node is the **top of the contiguous contain run** containing it - the highest ancestor (itself
  included) storing `contain`, which is the element whose specified value is `contain` because its
  parent is not. Nested contain-inside-contain therefore resolves to the outermost of the run, and
  a contain element under an `auto` parent scopes to itself. The `user-select` rules of
  [text-editing-v1.md](text-editing-v1.md) section 6 are unchanged: `user-select: none` islands are
  skipped, and a scope selection persists like a drag selection (until the next press, or until a
  covered node leaves the scene, goes hidden, becomes unselectable, or a rebuilt node takes its
  id). The chord is Ctrl+A, and Meta+A with no Control held (the macOS spelling); Alt-held never
  counts, and Ctrl+Meta does not - the same shape as the copy chord. Implemented (#1326 slice
  3c): the chord captures the scope at chord time and installs its full extent (first node's
  bytes in the controller, extent indices on the plain-data range); every covered node paints
  its segment (first `[begin, size)`, middles whole, last `[0, end)`), and copying joins the
  live segments - one newline between blocks, none trailing, at most 64 KiB or nothing writes.
  A press dragged across nodes installs the same extent form; its snapshot is taken at press
  over the press node's contain scope when it has one, so a drag cannot cross a contain
  boundary. Still deferred: selection over spanned text and accessibility exposure of the range.
- **Range across `Text` nodes** inside one scope, in reading order, with a bounded size and a
  plain-text copy that puts a newline between blocks. The controller refuses a range across scopes.
- **Selection paint and handles**: `::selection` (#1306), and touch handles for static text as for
  fields (G-02 in text-editing-v1.md). Implemented (#1326 tail): a readable static selection paints
  its two endpoints as 12 dp grab dots (a paint-only decoration flag; editable fields keep their
  own gesture), with a 44 dp square touch target (22 dp radius) centred on each dot. A touch press
  inside that target claims the pointer and drags only the grabbed endpoint - the other stays the
  anchor - and the input pump declines gesture-pan for the drag, so the handle wins before scroll.
  Dots disappear with the selection: they are set only while a readable range is published.
- **Drag-select autoscroll**: while a selection drag is held within 32 logical px of its nearest
  scroll ancestor's viewport edge - or past it - that ancestor steps every frame. The rate ramps
  linearly across the edge zone and caps at 1600 logical px/s (the frame's dt is capped at 50 ms);
  the endpoint is re-hit against the moved content so the selection follows what the user sees.
  The nearest scroller wins, one at a time, and there is no chaining; a pointer past the outer box
  keeps scrolling the last resolved container. Release/cancel/end-of-gesture stops it, and a
  scroller at its limit requests no further frames. The step reuses `scroll_by` (clamped offset,
  one Scroll event, Paint|Render dirt) - no separate timer or animation system.
- **Long-press word**: a touch long-press the gesture arena wins selects the word under the point.
  It reuses the press path with a click streak of 2, so the boundaries are the double-click ones
  (`text::word_set`), and a following drag extends from that anchor; it runs whether or not the
  node has an `onLongPress` handler (the context-menu translation still runs on top).

## 5. Context menu

Decided 2026-12-05 (#1327): the default menu is **drawn by Tessera on the overlay layer**, identical
on every platform, themed, operable by keyboard and screen reader, and replaceable.

- Items: Copy, Cut, Paste, Select All, Undo, Redo. Enabled state follows the selection, the
  clipboard and the field (secure fields offer no Copy or Cut; read-only fields offer Copy and
  Select All).
- Triggers: secondary button, Shift+F10, the Menu key, and long-press on touch (the arena decides
  between the menu and the selection handles).
- `onContextMenu` on `View`, `Text`, `Button`, `TextInput`, `TextArea` and `Scroll` carries the position
  and whether the trigger was the keyboard (issue #1327, implemented);
  `preventDefault` suppresses the default menu; the `ContextMenu` library component builds app menus.
- It depends on the overlay work (#1210, #305). Destructive items confirm
  ([platform-shell-v1.md](platform-shell-v1.md) section 4).

## 6. Gesture and pointer props

The #1328 items are decided (issues #1327, #1328, #1861; see [react-compat.md](jsx-intrinsics-v1/react-compat.md)):
`onDoubleClick`, `onLongPress`, `onWheel` and the gesture props `onTap`, `onDoubleTap`, `onDrag`,
`onSwipe`, `onPinch`, `onRotate` (plus the `on...Capture` forms) are accepted on ordinary elements.
`onWheel` carries `WheelEvent`, `onDoubleClick` a `ClickEvent` the router synthesizes from two clicks
on one node within 500 ms and 8 px, and `onLongPress` a `LongPressEvent` the input pump dispatches at
the press point. The six gesture props carry `GestureEvent` from the arena through capture / target /
bubble ([common-and-events.md](jsx-intrinsics-v1/common-and-events.md) section 2,
[scroll-and-gestures-v1.md](scroll-and-gestures-v1.md) section 5.3). Drag is ADR-091.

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

- The default effect is `stretch` for **touch, pen and trackpad** (every continuous input) and
  `none` for a notched wheel; it is the same effect on every platform. The `platform` request of
  [animation-v1.md](animation-v1.md) section 7 is an explicit opt-in, never the default.
- Shape, resistance and spring come from the selected `ScrollPhysicsProfile`
  ([scroll-and-gestures-v1.md](scroll-and-gestures-v1.md) section 3, `scroll_physics.hpp`, issue
  #1861). The neutral `Default` profile holds the normative values of animation-v1 section 7
  (`max_stretch_ratio` 0.12, `max_stretch_px` 64, stiffness 220, damping 26, `visual = max * raw /
  (raw + max)`); the platform profiles change only this data. This section adds only which input
  uses them.
- A trackpad pushes the edge through the same resistance as a drag. The OS inertia events that follow
  a lift are accepted as they arrive (Tessera adds no inertia of its own); when no wheel event has
  arrived for `pad_release_ms` = 90 ms the spring returns to zero.
- Override: `overscroll-effect` and `overscroll-behavior` per container. Reduced motion turns every
  effect off.
- **Implemented (#1403)**: `scroll_motion.hpp` (`scroll_continuous`, the spring, `apply_wheel_scroll_continuous`),
  the content transform of `paint_overscroll.cpp`, and the pan integration in `InputPump`. A drag or a
  fractional wheel delta past an edge first unwinds an opposing stretch, then moves the offset, then
  stretches; only the last container of a scroll chain stretches. The content is scaled about the pulled
  edge (past the end the end edge stays put and the content grows toward the pointer; `bounce` shifts it
  instead), clipped to the scrollport; the box, its clip and the scrollbar are not transformed. On a sink
  that applies matrices the children are laid out unstretched and one matrix around them carries the
  scale, so glyphs, borders and images scale with their box; a sink without matrices (the CPU
  reference) stretches the boxes only. Hit testing keeps the unstretched geometry (the stretch is at most
  12% and only lasts while an edge is pulled or springing back). `glow` moves nothing: the same pull
  paints a soft grey band on the pulled edge, at most 24 px deep and growing with the pull, over the
  content and under the scrollbar. Reduced motion drops every effect.
- **Not verified on hardware**: the trackpad row was chosen by rule (the same behavior as touch on
  every platform), not by feel. Check it on a machine with a precision touchpad and change only the
  table entry if it feels wrong.

### 7.2 Wheel (`notch`)

Implemented (#1274): `apply_wheel_scroll_smooth`, enabled by `AppHost::attach_input_router` (a headless
router stays immediate). The HAL does not carry a separate wheel kind yet, so a delta whose non-zero
components are whole notches is `notch` and anything fractional is `continuous`
(`is_notch_wheel`). Keyboard scrolling is implemented (#1402,
`key_scroll.hpp`): an unconsumed arrow, Page, Home or End key without a modifier scrolls the focused
node's container, else the one under the pointer; a text field, a focus group and a fired accelerator take
the key first, and a container at its edge hands the key on only while `overscroll-behavior` chains.
Home and End jump (they do not ease).

| Row | Tessera default | Override |
|---|---|---|
| Step | `wheel_step_px` = 100 logical px per notch (`kPixelsPerWheelUnit`), the browser distance | runtime config |
| Smoothing | on: each notch adds one step to a clamped target; a lead point approaches the target exponentially and the offset approaches the lead, both with `wheel_smooth_tau_ms` = 35, so the velocity is continuous across notches; the move ends within `wheel_smooth_cap_ms` = 300 of the last notch | `wheel_smoothing` = false in runtime config |
| Retarget | a notch during a move extends the target without a jump | none |
| Reduced motion | jump to the target | none |
| Overscroll | none (7.1) | none |

`continuous` wheel deltas are applied 1:1 and are never smoothed again. `scroll-behavior` keeps its CSS
meaning (programmatic scroll and navigation only) and does not change wheel or keyboard scrolling.
Keyboard: arrow keys move `key_step_px` = 40 (`kKeyScrollStep`), Page Up and Page Down move 90% of the viewport, Home
and End jump to the edge, all with the same smoothing as a notch. The smoothing is driven by the
frame loop and the loop idles at rest.

### 7.3 Fling (touch and pen)

- Release velocity is taken from the pointer samples of the last `fling_window_ms` = 100 ms, and is 0
  when the newest sample is older than 80 ms.
- The clamp, decay and minimum speed are data of the selected `ScrollPhysicsProfile`. The neutral
  `Default` profile clamps to `fling_max_px_s` = 8000, decays as `v *= 0.998 ^ dt_ms` (time constant
  about 0.5 s) and stops below `fling_min_px_s` = 20; the platform profiles may change those values
  (scroll-and-gestures-v1 section 3).
- A fling that reaches an edge of an inner container whose `overscroll-behavior` is `auto` hands
  the remaining delta and momentum to the next scroll ancestor (scroll-and-gestures-v1 section 4);
  `contain`/`none` stop it. The last eligible container of the chain hands the profile's
  `fling_edge_share` of `v` (capped at `fling_edge_max_speed`: 20% and 1500 px/s in `Default`) to
  the overscroll spring (7.1) and stops; with `none` it just stops.
- Under reduced motion edge bounce is off (so nothing goes to the spring) and the fling coasts on
  the profile's stronger `reduced_motion_fling_decay_per_ms`, so it travels less and stops sooner
  instead of dropping the momentum at once.
- A new pointer down cancels a fling without a jump. A drag below the slop of section 3 is a tap.
- Implemented (#1403; nested hand-off and profiles #1861): `start_fling` /
  `advance_scroll_motion` / `pan_release_velocity`, plus pan delta chaining and fling momentum
  handoff across nested scroll containers governed by `overscroll-behavior`, with the physics
  data in `ScrollPhysicsProfile` (`scroll_physics.hpp`) and the reduced-motion shortening. Beyond a
  final edge there is no fling: the spring takes the part of the release velocity that points
  further out, capped at the hand-off speed. A drag fast enough to be claimed as a swipe pans and
  flings like a slower one. The fling and the spring tick the host's frame loop and nothing else.

### 7.4 Scrollbar

Implemented (#1274) for mouse and pen: `scrollbar.hpp` (geometry, show, hold, fade), the thumb paint
(`paint_scrollbar.cpp`) and the router's hover, drag and paging (`input_dispatch_scrollbar.cpp`).
Touch scrolls by dragging the content and never meets the track.

- Painted by the engine as an **overlay** (it does not take layout space unless `scrollbar-gutter:
  stable`, whose reservation is the thumb's width): a thumb 8 px wide with a 24 px hit target, a
  minimum thumb length of 24 px, never stretched by overscroll.
- Thumb length and position come from the **logical** content length. A virtualized list reports its
  logical length, not the realized rows (ADR-087).
- Visibility: the thumb appears on scroll, when the pointer is over the container, and while it is
  dragged; it stays `scrollbar_hold_ms` = 800 ms after the last activity, then fades out over
  `scrollbar_fade_ms` = 150 ms. After the fade the window returns to zero presents. The hold is a timer wake source (#1404): the window
  device owns a `TimerQueue` on its loop, `AppHost` schedules one wake for the end of the hold, and only the
  150 ms fade ticks frames; a thumb the pointer pins needs nothing until the pointer moves. The per-frame
  scene walk runs only while something moves or `scroll_activity_epoch` changed. Reduced motion hides the
  thumb with no fade.
- Interaction: drag the thumb (pointer capture); a click on the track moves one page (90% of the
  viewport); no thumb and no hit target when the content fits.
- Style (#1405): `scrollbar-gutter`, `scrollbar-width` (`auto` 8 px thumb in a 24 px hit target, `thin` 4 px in
  16 px, `none` no thumb and no hit target) and `scrollbar-color` (thumb, then track; a track with alpha
  paints a lane behind the thumb) are implemented, and `direction: rtl` puts the vertical thumb on the left.
  The `scrollbar-gutter: stable` reservation follows `scrollbar-width` too (8 px for `auto`, 4 px for
  `thin`, 0 for `none`, which paints no thumb), so the reserved space and the painted overlay are the
  same width; `scrollbar-width` is a layout input, so changing it reflows.
  A pointer holding the thumb (hover over the track, drag) makes it 45% denser. Without `scrollbar-color`
  the thumb is the neutral grey; the library `ScrollableArea` (#1280) sets `scrollbar-color` from `--border-strong`, which every theme already solves to 3:1 against its surfaces. The scroll style properties reach nodes through the scene style sync, so a
  window honours them, not only a test that calls `sync_scroll_style`.

### 7.5 Tests

Implemented (#1274): `scroll_wheel_smooth` (classification, one-notch easing, accumulation, the 0.3 s
cap, reduced motion, chaining against the target, the router switch), `scrollbar` (geometry,
hold-then-fade timeline, pointer pin, reduced motion, the painted thumb) and `scrollbar_pointer`
(hover pin, thumb drag with capture, track click paging, hidden thumb, touch and other buttons).

Implemented (#1402, #1403, #1404, #1405): `key_scroll`, `scroll_motion` (resistance, unwind, spring,
trackpad release, release velocity, decay, edge hand-off, nested chains), `scroll_fling` (touch drag
and flick through `InputPump`, the stale release, the catching press, the stretch paint),
`scrollbar_look` (width, colour, RTL), `app_host_scroll_timer` (the parked hold, the fling and the
spring in the host loop).

A lavapipe golden (#1405, `scrollbar_golden`, `tests/golden/gpu/scrollbar/scrollbar.png`, one contact sheet of five
cells) pins the default thumb, `scrollbar-width: thin` with `scrollbar-color`, a stretched end edge, the `glow`
band and a stretch with text in it; the
test skips without a Vulkan device and is registered on the lavapipe lane only. A capture that scrolls shows
the thumb until it fades, so a fixture that does not want it simply does not scroll.

### 7.6 Not decided here

Caret width and blink (what is built is in [text-editing-v1.md](text-editing-v1.md)), access keys and cursor
shape.

## 8. Focus ring

Decided 2026-12-30 (owner, #1325): the focus ring shows for **keyboard focus only**, on every platform,
text fields included (a browser also rings a text field focused by the pointer; Tessera does not).
`:focus-visible` carries the ring; `:focus` alone draws none.

A focus move made by code follows the modality of the last press, as the browser's `:focus-visible`
heuristic does:

| Last press | A programmatic move (overlay first focus and restore, `ref.focus()`, a label press, a chart's arrow keys, `autoFocus`) |
|---|---|
| A key, without Control, Alt or Meta | shows the ring |
| A pointer (mouse, touch, pen) | draws no ring |
| None yet | draws no ring |

A Control, Alt or Meta chord is an application shortcut and changes nothing. Requesting the node that
already has focus leaves its ring as it is. A component whose frame draws the ring for a descendant
(`InputGroup`, `NumberInput`) uses `:has(:focus-visible)`, never `:focus-within`. The engine answers that
exact form from a bit `FocusManager` sets on the ring's ancestors, so it restyles like `:focus-within`
and does not turn off incremental restyle as other `:has()` arguments do. A text field may still
style `:focus` (a border color) for pointer focus; the bundled library does not.

Measured against Chromium 159 on 2026-12-30 with Playwright, and where Tessera differs on purpose or
is narrower:

- Chromium rings a text field focused by the pointer; Tessera does not (decision above).
- Chromium rings a programmatic focus made before any input; Tessera does not (no keyboard yet).
- Chromium also turns the ring on when a key is pressed on an element the pointer focused; Tessera
  leaves it until focus moves or a key navigates.
- Chromium hands the ring on from the previously focused element; Tessera remembers the last press,
  which gives the same answer for the cases in the table.

Implemented: `FocusManager::note_input` and `request_focus`
([`focus.hpp`](../../include/tessera/ui/scene/focus.hpp)). Tests: `focus_ring_modality`, `focus`,
`focus_policy`, `input_dispatch`, `tree_chart`, `overlay_host`.

## 9. Hover and press styles

Decided 2026-12-30 (owner, #1325): hover and press styles **come from the theme**, not from the OS.

Current code (read 2026-12-30):

- **Matches** for the bundled library: its components paint `:hover` and `:active` with theme tokens
  (the derived `-hover`/`-pressed` roles,
  [theme-generation-v1.md](theme-generation-v1.md) section 6.1). Tests: `library_button_style`,
  `library_controls_style`.
- **Differs** for bare intrinsics: the user-agent sheet gives `Button`, `TextInput`, `TextArea` and links
  fixed browser colors on hover and press (`ua_stylesheet.cpp`,
  [ADR-063](../../decisions/ADR-063-browser-matching-user-agent-defaults.md)), not theme tokens. App or
  theme CSS overrides them. The same holds for the ring color of `:focus-visible` there.

Neither case reads an OS style.

## 10. Undo and redo

Decided 2026-12-30 (owner, #1325): undo and redo are **scoped to one text field**. There is no
window-wide or app-wide undo stack.

Current code matches: each field's `EditController` owns one `EditHistory`, and Ctrl+Z, Ctrl+Shift+Z,
Ctrl+Y and the context menu act on that field only
([text-editing-v1.md](text-editing-v1.md), "Undo/redo history"). Tests: `text_edit_history`,
`text_undo`.

## 11. How a row is added

Every behavior in this spec has: the Tessera default, what an app overrides (CSS property, prop or
hook), the OS inputs if any (section 2), and the test that proves it. A row without a test is marked
**not implemented**.
