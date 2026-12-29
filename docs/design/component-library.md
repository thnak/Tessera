# Component library and design system

Status: design; a product layer; stages 0 and 1 ship in V1 and stages 2 to 6 after V1 (decided 2026-11-13, replacing the 2026-11-08 decision that the whole library ships after V1; V1 is defined in the [glossary](../reference/glossary.md), staging is in [ADR-032](../../decisions/ADR-032-bundled-component-library.md)). Decisions: [ADR-032](../../decisions/ADR-032-bundled-component-library.md) (bundled component library), amended by [ADR-047](../../decisions/ADR-047-component-library-layers-and-design-language.md) (layers, theme versioning, Instrument design language, catalog and stages).

The framework provides primitives; a bundled component library makes it usable without every
team rebuilding inputs, dialogs, menus, and data grids.

## 1. Scope

- A separate package built on public Tessera APIs, not part of the core renderer.
- Source components compile to the same C++/scene graph; no JS runtime.
- Accessible by default; themable via design tokens; deterministic for goldens.
- Ships source + generated C++, not opaque binaries.

## 2. Design tokens

- Colors, typography, spacing, radii, elevation, motion, breakpoints, z-layers.
- Semantic tokens (`surface`, `on-surface`, `danger`, `focus-ring`) over raw palette.
- Themes: light/dark/high-contrast; token overrides per app/surface.
- Token changes are style-only; a change that only edits a token value does not require recompiling components. Which other token changes (renames, new tokens) do require it is not specified.
- Tokens are versioned; visual changes require golden updates.
- The Instrument tokens ship as `packages/tessera-ui/themes/instrument.theme.json`: four themes
  (`instrument-light`, `instrument-dark`, `instrument-high-contrast`,
  `instrument-dark-high-contrast`) with an identical token set, each carrying a `themeVersions`
  entry. Apps pin a theme with `assets.themePins`
  ([`stylesheet-v1.md`](../specs/stylesheet-v1.md) section 9.1). Contrast is a test, not a review
  step: every text pair meets 4.5:1 (7:1 in high-contrast) and every indicator pair 3:1
  (`tests/unit/instrument_theme_tests.cpp`).
- The Instrument mock's proposed tactile material layer is ported as a **separate**
  `packages/tessera-ui/themes/instrument-material.theme.json` (#1885): the same theme ids and core
  token values plus the `--mat-*` gradient, shadow, glow and radius recipes. It is loaded only by the
  gallery's `instrument` and `material` pages, so Instrument core stays flat until the direction
  call in #618 item 1 settles. The `material` page draws one tile per recipe, with a golden per
  theme (`material_*`).

## 3. Catalog

Stage numbers refer to section 8. Behavior primitives (press, toggle, focus scope, roving focus,
dismissable layer, list/grid navigation, typeahead) are stage 0 and are not listed per component.

**Primitive form (issue #236, decided while building).** A primitive is a *component*, not a hook:
a primitive is shared across packages, and a custom hook is expanded per call site inside one
project ([`custom-hooks-v1.md`](../specs/custom-hooks-v1.md)). Each is
one file in `packages/tessera-ui/primitives/`, draws nothing, and owns role/name/state plus its key
behavior through key-guarded handlers (jsx-subset-v1 section 9.2). Headless evidence:
`primitives` (`tests/unit/primitives_tests.cpp`).

| Primitive | Contract | Status |
|---|---|---|
| `Press` | `button`, focusable, `pressed` class on pointer down or Enter/Space; stays a primitive; the library `Button` keeps its own `useState` until nested components attach their behaviors (#1174) | done |
| `Toggle` | `switch`, focusable, `aria-checked` flips on activation; no hook (decision, #643: one `useState` flip is not engine behavior) | done |
| `DismissableLayer` | `dialog`, Escape closes (`display: none`); focus restore is the composer's; no hook (decision, #643: a key-guarded `setOpen` needs no engine behavior, and `useFocusTrap` already covers the focus half) | done |
| `FocusScope` | now `useFocusTrap` (#643; wrapper deleted): Tab trapped, focus moves in, previous focus restored on hide | done |
| `RovingFocus`, `RovingFocusVertical`, `ListNavigation` | now `useListFocus` (#643; wrappers deleted): one Tab stop, arrows wrap, Home/End, `typeahead`; grid navigation is not done | done |
| `Slider` | `slider` with `aria-valuenow/min/max`; arrows, PageUp/Down, Home/End, clamped; pointer drag maps node-local `e.x` over the width from `onSizeChange` to a step-snapped, clamped value ([common-and-events section 3.1](../specs/jsx-intrinsics-v1/common-and-events.md), #532, #982) | done |
| `TextFieldState` | `TextInput` with value, `focused` and `touched` state as classes, name and required | done |
| `Checkbox` | `checkbox`, focusable, `aria-checked` flips on activation, payload-free `onToggle` tells the caller (#544) | done |
| `Radio` | `radio`, focusable, `aria-checked` is the group's `checked` prop, `onSelect` fires only when unchecked; the group owns the value and a `focusGroup` parent owns the arrows (#544) | done |
| `Progress` | `progressbar` with the caller's `aria-valuenow/min/max` (value clamped), not focusable; the children slot draws the fill; serves `progress` and `meter` (#544) | done |
| `Disclosure` | `details`/`summary`: a focusable `button` summary with `aria-expanded`, content `display: none` while closed (#544) | done |

Form-tag controls (issue #1041, ADR-059 group E): the lowercase tags `input type="checkbox"|"radio"|"range"`,
`progress`, `meter` and `details`/`summary` lower onto these styled components
([`html-aliases.md`](../specs/jsx-intrinsics-v1/html-aliases.md) section 3.8), which the file imports.
Tokens only, restyled by every theme; the page is `gallery --page tags` (`tags_<theme>` and `tags_rtl`
goldens, `gallery_tags_runtime` for keyboard and pointer through the real `InputRouter`).

The overlay tag `<dialog>` (#1052) lowers onto the styled library `Dialog` in the modal layer over
the overlay service (ADR-081): `open` controls it, `aria-label` becomes its `title`, and `onClose`
reports Escape and Back. The page is `gallery --page dialog` (`dialog_{light,dark,high_contrast}`
goldens, `gallery_dialog_runtime` through the real `InputRouter`); see
[`components/Dialog.md`](../specs/components/Dialog.md) section 9.

| Component | Over | Look and contract |
|---|---|---|
| `Checkbox`, `Radio` | the `checkbox`/`radio` contract of the primitives (controlled `checked`/`selected`) | `checkbox.css`, `radio.css` (#240) |
| `Range` | composes `primitives/Slider` controlled (the value lives in `Range` so the fill and thumb in the slot read it, #1072); controlled with `controlled` + `value` + `onChange(value: int)`, `disabled`; `input type="range"` with `value` sets `controlled` | `range.css`: `slider`, keys, drag, fill and thumb by flex-grow |
| `ProgressBar`, `Meter` | composes `primitives/Progress` | `progress.css`: `progressbar` semantics; `Meter` colors the fill good/warn/bad against `low`, `high`, `optimum` |
| `Details` | restates `primitives/Disclosure` (a component cannot forward `{children}` into another's slot) | `disclosure.css`: summary `button` with `aria-expanded`, body `display: none` while closed |

Styled stage-0 control (issue #239, in progress): `packages/tessera-ui/Button.tsx` with `button.css`
(variants `primary`, `secondary`, `ghost`, `danger`; sizes `md`, `sm`; a disabled state; tokens only).
It forwards `onPress` behind a `!disabled` guard ([jsx-subset-v1 section 9.4](../specs/jsx-subset-v1.md)).
Evidence: `library_button_lowering`, `library_button_style`, `library_button_runtime` (keyboard and
pointer through the real `InputRouter`), the native gallery captures below, and 15 lavapipe goldens
in `tests/golden/gallery/` (`gallery_golden_*`: three themes in every state, compact, 150% text, RTL).

Gallery (native lane): `samples/gallery` generates its page from `Gallery.tsx` and the shipped
`Button.tsx` at build time and renders every Button variant, size and the disabled state. The switches
are host state, not page logic: `--theme` (the three Instrument themes), `--density compact`,
`--text-scale 125|150`, `--rtl` and `--state hover|active|focus`. Density and text scale are token
overrides on the window root in `gallery.css` (`.g-root.g-compact`, `.g-root.g-scale-*`), direction is the
inherited `direction` property, and the library rules read tokens only, so no control-specific rule
exists for any switch. `gallery --capture out.png` is windowless and skips when there is no Vulkan
device; `gallery_capture_*` in ctest runs each switch. The web build of the gallery is #290.
`--page safe-area --device notch|gesture|keyboard|fold` shows the SafeArea page on a scripted device
(its size and window metrics are host state too); its 8 goldens are `safe_area_<device>_<light|dark>`.
Interim catalog of the primitives and their evidence: `primitives`, `focus_scope`, `guarded_handler`.

Subset gaps found: a component cannot forward a callback prop to an inner event, so `Press` cannot
pass `onClick` through; a plain `View` has no `disabled` prop.

| Group | Components (stage) |
|---|---|
| Foundations | Icon (0); Text, Heading, Label, Kbd, Code, Divider, Spacer, VisuallyHidden, SafeArea (1); AnimatedIcon (2) |
| Actions | Button, IconButton, ToggleButton, SegmentedControl, Link (1); SplitButton, CopyButton, FloatingActionButton (2) |
| Inputs | TextInput, TextArea, PasswordInput, SearchInput, NumberInput, Checkbox, RadioGroup, Switch, Slider, Select (1); RangeSlider, PinInput (2); ComboBox/Autocomplete, TagInput, DatePicker, TimePicker (3); DateRangePicker, ColorPicker, FilePicker/Dropzone, Rating (4); RichTextEditor, CodeEditor (5) |
| Forms | Field, Form (1, moved to TSX by issue [#70](https://github.com/thnak/Tessera/issues/70)); FieldSet, ValidationSummary (2) |
| Layout | Stack, Grid, Card, ScrollView, AspectRatio (1); Accordion/Collapsible (2); Splitter, TwoPane (3); Masonry (4); DockingLayout (5) |
| Navigation and shell | Tabs, AppBar, Sidebar/NavigationRail, BottomNavigation, Drawer, Breadcrumb, MenuBar, Toolbar, StatusBar, Navigator (2); Pagination, Stepper/Wizard, CommandPalette (3) |
| Overlays | Tooltip (1); Dialog, AlertDialog, Sheet/BottomSheet, Popover, HoverCard, Menu, ContextMenu, Toast, LiveCapsule (2) |
| Feedback and status | Spinner, Progress (linear/circular), Skeleton, Badge, Chip/Tag, EmptyState, Banner/Alert (1); Meter/Gauge (3) |
| Data display | List (1); Table, Tree, Timeline, Stat/KPI tile, Descriptions (3); DataGrid, TreeTable, PropertyGrid, Calendar (month/week/day) (4); Spreadsheet, Kanban (5) |
| Charts | Line, Bar, Area, Pie/Donut, Sparkline, Gauge (3); Scatter for large data, Candlestick/OHLC, Heatmap, Histogram, Box plot, real-time streaming with decimation, zoom/pan/crosshair, multi-axis (4); charts inside Spreadsheet, 3D charts (6) |
| Media | Image, Avatar (1); Carousel (2); QRCode (3); ImageViewer with zoom/pan (4); Video, AudioPlayer, Lottie (5); CameraPreview, QRScanner, PDFViewer, Map (6) |
| Motion and transitions | AnimatePresence (enter/exit), ViewTransition, SharedElement (2); PullToRefresh, InfiniteScroll, Sortable (drag and drop) (3) |

- `ScrollView` in the layout group is built as the tier-1 `ScrollableArea` (#1407); `Image` is the
  intrinsic `<Image>` element (asset/network `src`, responsive sources, placeholder, load events),
  not a TSX wrapper, and `Thumbnail`/`Avatar` carry the media looks.
- DataGrid builds on `VirtualGrid` (see [`virtualization-v1`](../specs/virtualization-v1.md)), selection, sorting, column resize/reorder, keyboard nav.
- Forms use [`forms-and-validation-v1`](../specs/forms-and-validation-v1.md); overlays use
  [`overlays-and-layers-v1`](../specs/overlays-and-layers-v1.md).
- AnimatePresence and SharedElement are specified in [`element-transitions-v1`](../specs/element-transitions-v1.md).
- ViewTransition, SharedElement and Navigator transitions wrap
  [`view-transitions-v1`](../specs/view-transitions-v1.md) ([ADR-035](../../decisions/ADR-035-view-transitions.md)).
- Charts are drawn with vector paths: polylines and arcs are `PathShape`s through the path seam ([ADR-057](../../decisions/ADR-057-vector-paths-thorvg-default-and-exit.md), [`chart-node-v1`](../specs/chart-node-v1.md) section 11), built in the order Sparkline, Line, Area, Bar, Pie/Donut with shared axis/legend/crosshair parts and #184 as the parity page; `filter` and `clip-path` are `Later`, so no glow, line shadow or clipped plot area; 3D and map components use custom elements ([`custom-elements-v1`](../specs/custom-elements-v1.md)), not core changes.
- Image decodes at display size times device pixel ratio (issue [#14](https://github.com/thnak/Tessera/issues/14)); Video and AudioPlayer use the platform media services of [`media-and-export.md`](media-and-export.md) and are specified in [`media-components-v1`](../specs/media-components-v1.md); Map is specified in [`map-view-v1`](../specs/map-view-v1.md) and PDFViewer in [`pdf-viewer-v1`](../specs/pdf-viewer-v1.md).
- `AppBar` and `WindowChrome` are framework shell components, not library components: they ship in
  the runtime, are imported from `"tessera"`, and are specified in
  [`window-chrome-v1`](../specs/window-chrome-v1.md) section 8.

### 3.1 Icons and animated icons (Iconify)

- Icons come from [Iconify](https://iconify.design/) icon sets, pinned by version and imported at
  **build time** (`tessera icons add <set>:<name>`). Apps never fetch icons from the Iconify API at
  run time: builds stay deterministic, offline and free of third-party requests.
- **License gate** from each set's metadata: MIT, ISC, Apache-2.0, BSD, CC0 and OFL-1.1 are
  accepted; CC-BY is accepted with attribution written to the generated notices; share-alike sets
  need an explicit opt-in; GPL-family, non-commercial and unknown licenses are rejected.
- Static icons become vector paths (ADR-004) and are tree-shaken. `currentColor` maps to the text
  color token; multi-color icons keep their palette unless `monochrome` is set.
- **Implemented (issue #238):** `tools/icons/` provides `tessera icons add <set>:<name>`. It reads
  pinned sets from an on-disk directory (`<dir>/<set>/{info.json,icons.json}`, never the network),
  runs the license gate per set, and emits only the referenced icons. The generated payload is the
  engine's own vector asset: one standalone SVG per icon (`icons/<set>/<name>.svg`, the
  `PaintKind::Vector` asset that `load_svg()` decodes into `PathShape` geometry and the paint pass
  tints, so `currentColor` follows the text color token), plus `icons.manifest` for
  `tessera_embed_assets`, `icons.g.hpp` accessors and `ICON_LICENSES.txt` attribution. Conversion
  rejects anything outside the static-icon subset (`<text>`, gradients, `use`, CSS classes, external
  references) with a diagnostic instead of rendering a different icon. The fixtures under
  `tests/fixtures/icons/` are a real Iconify pin (`@iconify-json/tabler@1.2.52`,
  `@iconify-json/mdi@1.2.3`, `@iconify-json/streamline-cyber-color@1.2.2`; exact files and hashes in
  `tests/fixtures/icons/PIN.txt`), plus synthetic metadata-only sets for the rejected license
  classes; the deterministic end-to-end output is the checked-in golden `tests/golden/icons/`.
- **Implemented (issue #530, leftovers #986):** the `Icon` component
  ([spec](../specs/components/Icon.md)), its gallery page and goldens, and the Chrome parity twin
  (`tools/parity/icons.html`, `scripts/ci/parity_gate.py --page icons`). The tool also emits
  `IconGlyph.tsx` (one `currentColor` `Path` per path or basic shape of every representable icon,
  with presentation attributes inherited from the root `<svg>` and attribute-carrying `<g>` groups;
  unknown tags/attributes and transforms stay absent), which `Icon` selects by name; `currentColor`
  is a tint (white document, `tint_current_color`, node `color`).
- **AnimatedIcon** ([spec](../specs/components/AnimatedIcon.md)) converts the SVG SMIL animations that animated Iconify sets use, plus CSS
  `@keyframes` inside the SVG, into Tessera keyframes at build time. Supported subset: `opacity`,
  `stroke-dasharray`, `stroke-dashoffset`, fill and stroke colors, path `d` when both shapes have
  the same command structure, `animateTransform` rotate/translate/scale, `begin` offsets and
  `<id>.end` chaining, `repeatCount`, `keyTimes`, `keySplines`, and linear/spline/discrete
  `calcMode`. Anything else reports `TESSERA_ICON_ANIMATION_UNSUPPORTED` and falls back to the
  static first frame, or leaves the icon out when its shapes cannot be drawn (a mask or filter).
  The tool writes `AnimatedIconGlyph.tsx` and `animated-icons.css` beside `IconGlyph.tsx`.
- Animated icons run on the animation runtime: they respect reduced motion (end state shown),
  pause when hidden and keep render-on-demand. The same presentation properties animate from
  ordinary CSS `transition`/`@keyframes` on a `Path` (issue #1322): `opacity`, `fill`, `stroke`,
  `transform`, `stroke-dasharray`, `stroke-dashoffset` and an equal-command `d` morph, so a
  line-draw or icon morph does not need the build-time converter.
- Lottie animations are a separate component (stage 5), not part of the icon path.

### 3.2 Safe areas, notches and folds

Specified in [`safe-area-v1`](../specs/safe-area-v1.md).

- `SafeArea` applies the insets from `SafeAreaChanged` and `FoldInfo`
  ([`os-events-v1`](../specs/os-events-v1.md)): notches and display cutouts, rounded screen
  corners, status/navigation bars, home indicator and the on-screen keyboard. An `edges` prop
  selects which sides apply.
- AppBar, BottomNavigation, Drawer, Sheet and Toast apply safe areas by default; content can opt
  out to draw edge to edge.
- `TwoPane` places content on each side of a hinge or fold and becomes one pane on unfolded or
  single screens.

### 3.3 LiveCapsule (floating status capsule)

Specified in [`live-capsule-v1`](../specs/live-capsule-v1.md); this section is the summary.

- A pill-shaped overlay anchored at the top center of the window that shows ongoing activity
  (timer, playback, upload or download progress, call, recording) without leaving the current
  screen. It is an in-app component, not the operating system's live-activity feature.
- **Placement**: on devices with a top display cutout it wraps the cutout, so the capsule reads as
  an extension of the hardware; elsewhere it sits under the top safe-area inset. This needs the
  cutout **rectangles**, not only insets: `os-events-v1` gains cutout bounds from Android
  `DisplayCutout` bounding rects; platforms without them (iOS, desktop, web) fall back to top
  center under the safe area.
- **States**: `minimal` (icon or dot), `compact` (leading and trailing slots around the cutout) and
  `expanded` (a card with content and actions). Tap expands, tapping outside or swiping up
  collapses. Size and corner radius morph between states with the spring runtime; reduced motion
  switches states with a cross-fade.
- **Activities**: an app-level queue with priority; at most one compact activity plus one
  minimal one are visible, others wait. Each activity owns its content through slots and ends
  explicitly or on a timeout.
- **Accessibility**: a polite live region announces start and end of an activity; the capsule is
  focusable, has a name from the active activity, and its expanded actions are reachable by
  keyboard. It never steals focus.
- **Power**: an idle capsule draws nothing new; progress updates follow render-on-demand.
- Mirroring activities into system live activities (iOS Live Activities, Android ongoing
  notifications) is a stage-6 platform integration.

### 3.4 Spreadsheet compared with DataGrid

- DataGrid shows typed records: one row per record, one column per field.
- Spreadsheet is cell-addressed (`A1`): range selection, fill handle, frozen rows and columns,
  merged cells, copy/paste as TSV, undo/redo and a deterministic formula subset (arithmetic,
  `SUM`, `AVERAGE`, `MIN`, `MAX`, `COUNT`, `IF`, references and ranges). Both share `VirtualGrid`.
- File import/export (`.xlsx`, `.csv`) is an optional package (stage 6), subject to the license
  rules in [`dependencies.md`](../specs/dependencies.md).

### 3.5 Field and Form IR generation (issue #70)

- `packages/tessera-ui/Field.tsx` and `packages/tessera-ui/Form.tsx` (with
  `packages/tessera-ui/tessera-package.json`, [`package-manifest-v1.md`](../specs/package-manifest-v1.md))
  are the single source of truth for the first two library components. Applications import them as
  `from "tessera-ui"` or `from "tessera-ui/Field"`; `from "tessera"` does not provide them (issue
  #234). They are: their names, `comp::` ids, declared prop records, destructuring
  defaults and node trees. Nothing builds their IR by hand.
- The build runs `tessera_codegen --emit-library-cpp` over both files (CMake lists the two sources as
  explicit dependencies) and compiles the generated `library_components_generated.cpp` into
  `tessera_library_components`. The public `library_components()` / `find_library_component()` /
  `make_library_component()` contract in `library_components.cpp` delegates to that registry.
- A source that does not lower cleanly (parse, analysis, lowering, or an unsupported default) fails
  the build; there is no hand-built fallback. The generator is a separate host executable linked
  against the lowering core, not the generated registry, so the data can depend on the generator
  without a build cycle. Cross-compiling builds cannot run the generator and compile a committed
  copy; every host build compares that copy with the freshly generated unit and fails loudly when it
  is stale.
- Defaults are authored where React puts them, as destructuring defaults on the props parameter
  (`label = ""`, `validators = []`, `required = false`); lowering stores them as `Prop::default_value`
  and codegen initializes the generated field with them. `?` in the props alias remains the separate
  "may be omitted" flag.
- Determinism: the generated file has no timestamps or absolute paths, and identity is stamped by
  `assign_library_identity` from the fixed `tessera.library` salt: a component id is a hash of its
  source path and name, and a node id a hash of its source path and structural path
  ([`automation-ids-v1.md` section 2.1](../specs/automation-ids-v1.md)). No index-derived band is
  used, so adding a library component does not move the ids of the existing ones; the committed
  codegen goldens pin the stamped numbers.
- `tests/unit/library_tsx_parity_tests.cpp` re-lowers the committed TSX in-process and compares the
  result with the embedded IR (stamped identity excluded), including spans, defaults and text-run
  shape. It is the staleness guard: editing a TSX source without rebuilding the embedded data fails
  the suite, as does regenerating it from a changed source.
- **Prop expressions (issue #1378).** The writer re-spells each IR expression as the `ir::make_*`
  call that rebuilds it, and each constructor has its own arity: `make_binary`/`make_unary`/
  `make_conditional` take one `ExprPtr` per operand while `make_call`/`make_array` take a container.
  A top-level conditional prop (`aria-invalid={error !== ""}` on a `Text`) is the case that exposed
  a shape which compiled nowhere; `tests/unit/library_emit_tests.cpp` pins the emitted argument
  shape per expression kind, so the mismatch is caught without compiling the generated unit. A
  rejected expression now also reaches the caller with its reason (the node emitter used to leave it
  on an internal field, producing an empty diagnostic).
- **Parts (ADR-064 tier 4).** `Field` exposes its two text parts to a theme through `::part()`
  ([`component-parts-v1.md`](../specs/component-parts-v1.md)): the label is `field-label`, and the
  value and error texts are `field-status` (a theme may style both together, or distinguish the
  error by the text it carries). `part` is a space-separated literal list, so codegen emits
  `set_part(...)` on the `Text` node and a stylesheet can reach it with
  `Field::part(field-status)` (the compound before `::part` matches the component instance, so a class
  of the component's inner box does not work there).

### 3.6 Astryx catalogue: blocked components and partial builds

The catalogue under [`component-catalogue/`](component-catalogue/README.md) was implemented in one wave
(the specs stay even when the component is blocked). A component is blocked by a missing platform
capability, never by a suppressed diagnostic.

| Component | Status | Missing capability |
| --- | --- | --- |
| ContextMenu | built (#1327) | `onContextMenu` dispatch on View/Text/Button/TextInput/TextArea/Scroll with `e.preventDefault()`; `anchorPoint` on `Overlay` (ADR-081 decision 3) |
| Markdown | built (#1615) | runtime intrinsic plus `MarkdownBinding` parser/renderer; mixed block children are produced by the binding, not a heterogeneous `.map` template; Markdown inside list templates and a gallery page/golden remain deferred |
| Tour | built (#1616) | stable-id overlay anchor (`anchorId` + `anchorFallback`), anchor ring and scrim cutout on the OverlayHost (`ring`, `cutout`), steps as a record list (ADR-134) |
| LinkProvider | partial | built in `Link.tsx` over a handler context (#1612): `onNavigate(href)` for every Link with an `href` and no `onFollow`. No `external` policy (no TSX action opens a URL); `BreadcrumbItem` does not read it, because a context reaches only the module that declares it |
| InternationalizationProvider | partial | the runtime locale scope landed (#1613: `LocaleScopeRuntime`); no window host owns one and TSX has no intrinsic or attribute that sets a scope, so the provider component cannot be written |
| BottomSheetSwitcher | built | named and indexed slots (ADR-131) and `panels.length` (ADR-134), so an out-of-range `active` shows the first panel; a swap moves focus into the new panel (`<Overlay focusScope>` and `focusFirst()`, `library_bottomsheet_switcher_runtime`) |
| SankeyChart | built (#1614) | `ChartSurface::make_sankey` and the `type: "sankey"` records; node and link keyboard focus, node drag and ribbon grow-in are not built |
| Carousel | built (#1617) | scroll rail with previous/next navigation buttons paging through the ref's `scrollBy`, fade edges driven by the live `onScroll` offset, and optional `PageControl` page dots (`pageCount`) driven by that offset |
| CommandPalette | built (#1610) | `shortcuts[i]` and `groups[i]` read by position (list indexing, ADR-134): per-row key hints and group headings over adjacent runs |
| Layout | built | named slots landed (ADR-131); panel resizing is composed with Resizable by the caller |
| FieldLabel, FieldStatus | built (#1386) | multi-root components (ADR-133); Field, TextField and TextAreaField compose them with unchanged scene trees; no status icon part |
| DropdownMenu, MoreMenu | built | forward their `{children}` into `Menu` (ADR-131); no markup of their own |
| ComplexSelector | built (#1610) | record options from a literal, a `useState<Row[]>` or a derived list (ADR-134); no start icon from data |
| OverflowList | built | not evaluated by the in-process GenUI sandbox (`GENUI_BUILD`) |
| Typeahead, Tokenizer | built | string callbacks (#1091): `onQueryChange` on both, `onCreate` for free-text tokens. Typeahead's result group headings landed with list indexing (ADR-134) |
| ListInput | partial | `onItemText(index, text)` reports an edit; the multi-field row API is not specified (record lists landed, #1610) |
| ColorPicker | built | [spec](../specs/components/ColorPicker.md); `hexToHsv`/`hsvToHex` pure functions. No `aria-valuetext` in TSX, so the area names its two percentages |
| Dropzone | blocked | no external file drag and drop reaches the scene: no `InputEvent` for files entering, moving, leaving and dropping over a window, no TSX surface for them (`useDropTarget` takes in-app draggables only, [drag-and-drop-v1](../specs/drag-and-drop-v1.md) section 7), and no window backend delivers them (Win32 needs an OLE `IDropTarget`, since `WM_DROPFILES` reports no drag-over; X11 XDND; Wayland `wl_data_device`) |
| FileInput | partial | no file drop (the Dropzone row) and no file-dialog binding: no window host owns a `ShellService` and TSX has no hook over the #1247 dialogs, so the app's `onBrowse` opens them |
| RadioGroup | partial | `RadioOptions` owns a string value (`value`/`onChange`, #1166, #1175). The slot form (a group that owns the value of hand-written `Radio`s) is blocked: a static context value rendered by a consumer in slot content is missing at first render (engine bug) |
| MultiSelector, PowerSearch, TransferList, TransferListSelector | partial | `defaultValue` seeds, TransferList's ordered Selected column with reorder controls, PowerSearch's typed field/operator/value filter editor and end-content slot, explicit `sheet` modal bottom sheets for touch, MultiSelector's in-popup search row / controlled value / `aria-multiselectable`, PowerSearch's `PowerSearchTokenRec[]` record token list and controlled value, and TransferList's controlled value / per-row disabled / optional icon props landed (#1618), as did PowerSearch's text callbacks for controlled use (`onSubmitText`, `onOpenEditor`, `onDraftField`/`Operator`/`Value`, `onSaveText`, #1091; the caller picks `sheet`, no automatic input-form detection). Still open: automatic sheet selection (the host does not yet push `useMediaQuery` contexts to generated components), and an end-content copy inside the sheet (one named slot, ADR-131) |
| TopNav, Outline | built | automatic More menu is TopNav `items` mode (#1654, #1669); scroll-spy is the caller-composed `ScrollSpy` (#1653) |
| Timer | built | ticks itself with `useNow` (#1611) from `startedAt` while `running` |
| Timestamp | built | relative time ticks with `useNow` (#1611); the multi-row hover card composes `HoverCard` (label + ISO date/time, plus the relative words in relative mode) |
| TreeTable | built | `TreeTable`/`TreeTableRow`/`TreeTableLeaf` over `DataGrid` with `role="treegrid"`; `aria-level` reaches UIA and AT-SPI ([spec](../specs/components/TreeTable.md)). Engine-wide gap left: a collapsed node is not told apart from a leaf (no UIA ExpandCollapse, no AT-SPI `EXPANDABLE`) |
| PropertyGrid | built | editors are slots ([spec](../specs/components/PropertyGrid.md)); gallery `--page data-views` |
| Masonry | built | over `display: grid-lanes` ([spec](../specs/components/Masonry.md)); not virtualized (virtualization-v1 excludes masonry) |
| Thumbnail | built | `src` takes an asset path or an `https://` URL, lazy, with `onLoad`/`onError` (#1300) |
| Sortable | built | controlled list over `useDraggable`/`useDropTarget`; Space-arrow keyboard drag and move buttons; no FLIP motion or drag layer yet (drag-and-drop-v1 section 7) |
| Kanban | built | controlled columns and cards, drag or buttons, focus follows a card across columns; no column reorder, card content beyond a title, or scrolling columns (a scroll container clips the lifted card) |
| MenuBar | built | data-driven one-level menus ([spec](../specs/components/MenuBar.md)); submenus, F10/Alt, mnemonics and the platform menu bar are not built |
| StatusBar, SplitButton, FloatingActionButton | built | [StatusBar](../specs/components/StatusBar.md), [SplitButton](../specs/components/SplitButton.md), [FloatingActionButton](../specs/components/FloatingActionButton.md) |
| InfiniteScroll, PullToRefresh, QRCode, AnimatedIcon | built | specs under [`components/`](../specs/components/_template.md); `QRCode` needed the `qrPath` built-in and a computed `Path` `d`; open engine gap: the animations of a removed node are not cancelled |

## 4. Contracts

- Every interactive component: role/name/state/actions, keyboard behavior, focus ring,
  disabled/read-only, touch target, text scale, high contrast, reduced motion.
- Controlled/uncontrolled patterns are consistent across inputs.
- Overlay components follow focus trap/restore/dismiss rules.
- Loading/empty/error states are explicit, not ad-hoc.
- No component reaches into app globals or raw OS/GPU handles.
- Composition over configuration; slots/children are deterministic.

## 5. Theming and density

- Token-based; no hardcoded colors/spacing in components.
- Density modes (comfortable/compact) affect spacing/touch targets explicitly.
- RTL (right-to-left)/bidi (bidirectional text)-aware; icons mirror only when their meaning is directional.
- Platform conventions (keyboard shortcuts, menu order) are overridable.

## 6. Testing

- Unit: state/interaction/keyboard/focus/validation. The `library_behaviour_*` suites
  (`tests/unit/library_behaviour/`) compile fixture pages with the shipped TSX and drive them through
  `TestApp` and the real input router.
- Semantics snapshots (dump of the accessibility tree, see [`accessibility.md`](accessibility.md)) + accessibility checks (names/roles/actions).
- Golden (reference-image, see [glossary](../reference/glossary.md)) tests: default/dark/high-contrast, compact/expanded, RTL, text scale.
- Headless (no window; see [`headless-automation-v1`](../specs/headless-automation-v1.md)): keyboard/pointer/IME (input method editor)/overlay/data-grid scripts.
- Visual regression across themes/densities; no real GPU baselines.

## 7. Packaging

- `tessera-ui` package with source, generated code, tokens, docs, examples.
- SemVer (semantic versioning); visual breaking changes documented with migration/golden updates.
- Tree-shake at build time; unused components not linked.
- Licenses/fonts/icons packaged and documented.

## 8. Roadmap

Defined by [ADR-047](../../decisions/ADR-047-component-library-layers-and-design-language.md).
Each stage ends when every listed component meets the definition of done (accessibility contract,
headless interaction test, gallery page, documented parts, goldens per theme variant), the gallery
is published for native and web, and the stage's starter template builds only on public library
components.

| Stage | Goal | Contents (section 3) | Starter | Prerequisites |
|---|---|---|---|---|
| 0 | Foundations | Package imports and Field/Form move (#70), `::part()`, Instrument tokens and fonts, behavior primitives, Icon with the Iconify import tool, gallery skeleton | none; exit is one styled Button end to end, shown in the web gallery | front end, stylesheet engine |
| 1 | A settings screen | Core controls, inputs, layout, feedback, SafeArea, Image, List, Tooltip | Settings | stage 0 |
| 2 | A multi-screen app | Overlays, LiveCapsule, app shell (MenuBar, Toolbar, StatusBar, AppBar, Sidebar, Tabs), Navigator with ViewTransition/SharedElement, AnimatedIcon, Carousel | App shell | overlays spec, ADR-035, cutout bounds in `os-events-v1` |
| 3 | CRUD and simple dashboards | Table, Tree, Splitter, TwoPane, ComboBox, Date/TimePicker, CommandPalette, basic charts, Stat tile, Sortable | List-detail CRUD, dashboard | vector paths (ADR-004) |
| 4 | Desktop tools and monitoring | DataGrid, TreeTable, PropertyGrid, Calendar, ColorPicker, Dropzone, advanced charts, ImageViewer | Admin/monitoring console | virtualization, clipboard |
| 5 | Media, documents and editors | Video, AudioPlayer, Lottie, Spreadsheet, RichTextEditor, CodeEditor, DockingLayout, Kanban | Media or document app | media services, multi-style text runs, formula engine |
| 6 | Specialized | Map, 3D wrappers, CameraPreview, QRScanner, PDFViewer, spreadsheet file import/export, 3D charts, LiveCapsule mirroring to system live activities | none | custom elements, optional packages, platform services |

## 8.1 Detail design

Token schema (proposal):

```json
{
  "tokenVersion": 1,
  "color": {
    "surface": { "light": "#ffffff", "dark": "#121212" },
    "onSurface": { "light": "#111111", "dark": "#f2f2f2" },
    "danger": { "light": "#b3261e", "dark": "#f2b8b5" },
    "focusRing": { "light": "#0b57d0", "dark": "#a8c7fa" }
  },
  "space": { "xs": 4, "sm": 8, "md": 12, "lg": 16, "xl": 24 },
  "radius": { "sm": 4, "md": 8, "lg": 12 },
  "type": { "body": { "size": 14, "line": 20, "weight": 400 } },
  "motion": { "fast": 120, "normal": 200, "slow": 320 }
}
```

- Tokens are semantic; raw palette is internal. Components never hardcode colors/spacing.
- Theme selection (`light`/`dark`/`highContrast`) resolves tokens; per-surface overrides are
  scoped and versioned.
- `tokenVersion` follows SemVer; renames/major visual changes require migration + golden review.

Component API contract:

```cpp
struct ButtonProps {
    std::string label_key;     // i18n key, not raw untranslated text
    ButtonVariant variant;
    bool disabled;
    bool loading;
    std::function<void()> on_activate;  // generated binding
};
```

- Consistent controlled/uncontrolled pattern for inputs; no mixed state ownership.
- Every component exposes `disabled`, focus behavior, and a name/label contract.
- Slots/children are explicit; no hidden context/global state.
- Density (`comfortable`/`compact`) changes spacing/touch targets only through tokens.
- RTL uses logical start/end; icons declare `mirror` when directional.

DataGrid initial scope (ships after V1, see the status line):

- Virtualized rows/columns, selection, sorting, column resize/reorder, keyboard navigation.
- Editing/grouping/pivot are deferred with no release assigned (listed in section 9); the core does not depend on them.
- Headless mode exposes rows/cells for tests; semantic table/grid roles.

Testing contract:

- API/state tests, keyboard/focus, semantics snapshot, theme/density/RTL/text-scale goldens.
- No component ships without an accessibility contract and a headless interaction test.
- Visual changes require reviewed goldens; semantic token changes are versioned.

Gap-closure decisions:

- **G-25/Q-24** (gap and question ids in [`app-completeness-gap-resolutions-v1.md`](../architecture/app-completeness-gap-resolutions-v1.md)): token JSON v1 is semantic and SemVer-versioned; component API contract includes
  controlled state, focus, and accessibility; the initial DataGrid supports virtual rows/columns,
  selection, sort, resize/reorder, keyboard. Editing/grouping/pivot are deferred.
- Components ship styled by default on top of public behavior primitives, with `::part()` styling
  and eject (ADR-047); fonts are app assets unless the app opts into the bundled font pack.

## 9. Deferred/open questions

- Lottie: decided for ThorVG's loader ([ADR-154](../../decisions/ADR-154-lottie-through-thorvg.md), proposed).
- Spreadsheet formula engine scope beyond the stage-5 subset.
- Map tile provider and tile licensing.
- Video on Linux: closed by [ADR-138](../../decisions/ADR-138-media-engine.md) section 3: GStreamer
  is loaded at run time, never linked ([linux.md](media-engine/linux.md)).
- DataGrid editing/grouping/pivot.
- Bundled font pack: decided 2026-11-14 as an opt-in pack of IBM Plex Sans and IBM Plex Mono with its
  own version pinned by the theme version; delivered by issue #280
  ([`theme-versions-v1.md`](../specs/theme-versions-v1.md) section 5). `tnum` is not applied by the
  shaper (#966); Plex figures are tabular by default.
- Token rename migration tooling.
- 3D component wrappers.
