# What guibench builds by hand, and why

Feeds the fairness note of the gui-bench comparison. Honest scope: the app is written the way the
`samples/notes` app is (TSX screens, a C++ service, library components where one fits), and every
place where it is not is listed here. Measured against the reference geometry of the spec (1280x800,
scale 1): the capture matches it to the pixel at every point probed (sidebar 0..240, top bar 64 with its
border at y 63, metric cards at x 264 + 252k wide 236, chart card 264..904 x 216..536, filter card
920..1256, orders card from y 552, header border at y 595, row r at y 596 + 52 r, export button
1100..1196, search 676..956).

## From the framework's library (restyled, not rebuilt)

| Reference element | Tessera | How it is bent to the spec |
| --- | --- | --- |
| Export, Reset, Apply buttons | `Button` (primary, secondary) | CSS part overrides: 96x36 / 100x36 and the theme tokens (`--accent`, `--radius-md`, ...) set on `.app` |
| Live and compare switches | `Switch` (controlled) | `.tsw-track` / `.tsw-thumb` overridden to the 40x22 track and 18 px knob; the label part is hidden |
| Status checkboxes | `Checkbox` (controlled) | box 18 px, label margin 10 px; the check icon is shrunk to 14 px |
| Search field | `TextInput` | plain CSS; text typed reaches the service through one `bind::` handler (an event payload cannot be passed from TSX, #1221) |
| Scrolling content | `Scroll` | `overflow-y: auto` on a `View` does not scroll ("`overflow` on `View` does not create a scroll container", elements-other.md); `Scroll` is the only scrollable container |
| Hover colors, active nav, pressed state | CSS `:hover` and classes | no JS handler: the rules are `.nav-idle:hover`, `.orow:hover`, `.menu-item:hover` |

## Built by hand (no library part used)

- **Sidebar, brand, nav items, badge, user block.** Plain `View`s with the nav item as a component
  (`NavRow`). The library had no navigation component when the app was written; it now has `Sidebar`,
  `SidebarGroup` and `SidebarItem` (optional icon, count and level). The app keeps its own rows so that the
  recorded measurements stay comparable, and because the spec's icons are plain 16 px squares, which the
  library's named `Icon` does not draw.
- **Top bar** and its controls are absolutely positioned at the spec's coordinates.
- **Segmented control (Day/Week/Month).** The library `Tabs` has its own look and panels; three `View`s with
  `role="tab"` match the spec's 64x28 segments exactly. The library has had a `SegmentedControl` since
  2026-12-06; it was not tried here.
- **Metric cards, the 12-bar sparklines, the 24-slot revenue chart, the progress bars, the avatars, the pills.**
  Built from `View`s. The library also ships `BarChart`, `Sparkline`, `ProgressBar`, `Avatar`, `Badge`
  and `Card`; they were not tried, because the spec fixes per-element geometry (17 px bars in 25 px slots,
  compare mode with two 8 px bars, 120x6 tracks) and counts elements. A faithful "library" variant would
  draw different pixels and have a different node count.
- **Export menu.** An absolutely positioned `View` with a z-index over the content, shown by a service
  flag. An outside click does not close it (the spec only asks for the button and the items to close it).
  The library had no menu or popover when the app was written; it now has `Menu` (with `MenuItem`) and
  `Popover`, which open in the overlay layer and close on Escape and an outside press. The app keeps its own
  menu so that the recorded measurements stay comparable; a new app should use `Menu`.
- **Spinner.** The library `Spinner` is a ring with a dot; the spec wants a 24 px filled square with
  radius 6 turning once per second. A `View` with a `@keyframes` rotation, shown while live is on.
- **Search placeholder.** A `Text` laid over the field, with `pointer-events: none`, is shown while the field
  is empty. When the app was written the text field did not paint its `placeholder`; it does now (at half
  alpha, `src/ui/paint/paint_text_decoration.cpp`), so a new app needs no such `Text`. The app still sets both.
- **The 100 ms live timer.** There is no timer hook in TSX. `main.cpp` puts a `TimerQueue` on the window
  loop (`group.loop().set_timer_queue`) with a periodic 100 ms timer that calls `DashboardService::tick`
  and requests a frame; the service only owns the tick counter and the live flag.

## Show and hide without changing the tree

The framework keys its caches on a process-wide scene-structure epoch: any node gaining or losing a child
rebuilds the style tree and the layout input and re-walks every node (measured on the Linux box, 3000 rows,
about 33k nodes: 220-230 ms of UI-thread CPU for opening the export menu, vs 6 ms for a frame with no change).
A class change restyles only its subtree. So what the reference shows and hides is always in the tree here
and a class decides: the export menu (`menu-shut`), the spinner and the search placeholder (`hidden`, the
spinner with `animation: none` so a hidden one never asks for frames), and the compare bars of each chart slot
(two bars per slot, the first hidden and the second widened by the slot's `slot-single` class). The pixels are
identical (captures byte-compared before and after); the cost is a few hidden nodes. Opening the menu is now
about 24 ms, toggling compare about 28 ms. The cost that is left is the whole-tree sync a restyle still does
and the 3000-item content pass of the generated `App` update.

## Workarounds forced by the compiler

- **Per-item components.** An element of a `.map` template cannot take a dynamic `className`, a dynamic
  `style` or a dynamic `aria-label` (`TESSERA_CODEGEN_UNSUPPORTED ... deferred (per-item metadata
  storage)`, #1240). Everything that depends on the item (nav active state, segment state, bar height,
  avatar color, pill tone, progress fill) therefore lives in a component of its own: `NavRow`,
  `SegmentButton`, `ChartSlot`, `SparkTick`, `OrderLine`, `MessageCard`. Each adds one host node
  (`display: contents`) per item to the tree on top of the spec's element count. The nav items and the
  segments have no accessible name per item for the same reason (the name is a component prop instead).
- **Four KPI observables.** `kpis[0]` indexing is rejected, and a record cannot carry the sparkline list, so
  the service publishes `kpi0..kpi3` and `spark0..spark3` and `App.tsx` writes four `KpiCard`s.
- **Library hosts.** `Icon`, `IconGlyph`, `Button`, `Switch` and `Checkbox` are `display: contents` by the
  component-host default (ADR-136; the app sheet restates it); the checkbox tick shows only with `icon.css` loaded and the generated
  vector-asset bundle passed to the window and to the capture (`options.vector_assets`), else the box is
  empty with no diagnostic.

## Deviations and unknowns

- **Font.** IBM Plex Sans (Regular, SemiBold, Bold) from the framework's font pack, the only sans family
  in the repo with three weights. The reference's font is not named in the spec, so text widths differ
  slightly from it.
- **Page title.** The top bar title stays "Overview" on every page (the spec has one `PAGE_TITLE`).
- **Button label weight** is the theme's (regular); the spec only says 14 px.
- **Hover and wheel scrolling are not verified.** `WindowHost::post_input` clicks and typing work (checked:
  every nav, export open/close, live, compare, status checkbox, Reset, AMOUNT sort, typing into the search
  field), but a synthetic pointer move does not turn `:hover` on (the Reset button's hover background and the
  table row's never appear in a readback) and a synthetic wheel does not move the `Scroll`. The CSS rules
  and the `Scroll` are in place; confirm with a real pointer.
- **Captures** use whatever Vulkan device is present (the RTX 4060 here), not lavapipe, and no golden is
  checked in.
- **Idle behavior** (zero presents for a static scene) was not measured; `--frames N` forces N frames.
- **Rows.** Every filter, search or sort republishes the whole `orders` list; the rows are real nodes, not
  virtualized, as the spec asks. The engine windows an eligible `.map` by default (ADR-087), which would keep
  about 520 nodes whatever `--rows` is, so the orders table and the Messages feed say `windowing="off"`.
  The `list` scenario of the spec, the virtual list, is where windowing belongs and is not part of this app.

## Node count against the spec's element count

The spec counts 228 chrome elements and 11 per order row (the row, five cells, the avatar, the name, the
pill, the track and its fill): 558, 3,528, 11,228 and 33,228 at 30, 300, 1,000 and 3,000 rows.
`--bench` prints `bench-kinds`, and the realized tree here is 871, 5,191, 16,391 and 48,391 nodes (1.46x
at 3,000). Per row: the same 10 `View`s the spec has as elements plus the name, **plus four `Text` nodes (order
number, initials, status, amount) and one component host**. In the spec's apps the text of a cell, avatar or
pill is that element's own content; in Tessera text is a `Text` node, and a component instance is a node. Eight
more nodes are hidden by class (the menu, the spinner, the placeholder). The gap is the framework's model, not
an extra row or cell, and is reported with the results instead of being removed by flattening the cells (the
library's idiom is `Text` inside `View`).

## Phase 2

The Messages feed (`--nav 6`, wrapped bodies, 36 px avatars, 12 px gaps) and the empty page (`--nav 3`)
are implemented and captured; the `list` scenario (virtual list) is not part of this app.
