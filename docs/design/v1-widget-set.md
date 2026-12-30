# V1 widget set (decision note for #527)

Status: **superseded by the built component library** (2026-12-30). The whole stage-1 set and more is in
[`packages/tessera-ui`](../../packages/tessera-ui), and [#527](https://github.com/thnak/Tessera/issues/527) is
closed, so no V1 cut or owner-gated item below is pending. The note is kept as a record of the build order; its
tables and "not done" lines are not maintained. The catalog is normative in
[`component-library.md`](component-library.md).

#527 asked what the V1 widget set concretely is. The facts it rests on are decided and are not reopened here: stages 0
and 1 of [`component-library.md`](component-library.md) section 8 ship in V1 ([ADR-032
amendment](../../decisions/ADR-032-bundled-component-library.md), 2026-11-13), the library is
ordinary TSX in layers ([ADR-047](../../decisions/ADR-047-component-library-layers-and-design-language.md)),
and the web gallery (#290) is in V1 (2026-11-18, [library-farm-plan.md](library-farm-plan.md)
section 6). This note records the recommended answer, the order the farm builds it in, and the
exact points only the owner can settle. The catalog stays normative in `component-library.md`.

## 1. Recommendation

The issue's suggested default stands: **option C with B's cut as the fallback.** The set is whatever
the Settings starter template consumes, and the template is built first. If it needs more than
about 20 components, the set falls back to the named list in section 2 and the remainder moves to
V1.1. The reasons are the issue's: breadth without a maintained core is the failure mode the
comparison set shows, and one screen a stranger can build is the evidence the architecture needs.

## 2. The named V1 set (fallback list, 23 components)

| Group | V1 | Status (2026-12-18) |
|---|---|---|
| Foundations | Text, Heading, Divider, Spacer, VisuallyHidden | **Heading, Divider, Spacer, VisuallyHidden built** (#1063, #240; #1063 complete); Text stays an intrinsic |
| Actions | Button, IconButton, Link | **Button, IconButton and Link built** |
| Inputs | TextInput, TextArea, Checkbox, Switch, Select | **Checkbox, Switch, TextField (TextInput) and TextAreaField (TextArea) built** (section 8; focus/blur forwarding #1083); Select blocked (section 4) |
| Layout | Stack, Card, ScrollView | **Card, Stack built** (#1063 complete); the scroll container is `ScrollableArea` (#1407, the `ScrollView` slot) |
| Feedback | Spinner, Progress, Badge, EmptyState | **Spinner, Badge, EmptyState built**, Progress is `ProgressBar` (Chip and Banner, V1.1 under the fallback, are built too) |
| Overlay | Tooltip | **Tooltip built** (ADR-081; `Tooltip.tsx`, `tooltip.css`, `gallery_wavec_runtime` `test_tooltip`) |
| Media / data | Image, List | **List built** (static rows, section 8); **Image is the intrinsic `<Image>`** (asset or `https://` `src`, `srcSet`/`sizes`, placeholder, lazy, load events; `Thumbnail` frames it) |

Already carried by earlier work and not counted above: Field, Form, SafeArea, Icon (stage 0).

**Moves to V1.1 under the fallback (15):** SegmentedControl, PasswordInput, SearchInput,
NumberInput, RadioGroup, Slider, Grid, AspectRatio, Skeleton, Chip, Banner, Avatar, Kbd, Code,
Label.

**Built ahead of the decision (no harm if the cut is taken):** `Radio` and `RadioGroup` landed with
Switch and Checkbox because they share the controlled-input shape and one gallery page. Under the
fallback they ship as available components that are not part of the V1 exit gate.

## 3. Build order (farm)

Ordered by dependency, within [library-farm-plan.md](library-farm-plan.md) phases:

1. Controlled toggles: Switch, Checkbox, RadioGroup (**done**, this slice).
2. Foundations and layout: Text, Heading, Divider, Spacer, VisuallyHidden, Stack, Card, ScrollView (**done**; Text stays intrinsic and the scroll container is built as `ScrollableArea`, #1407).
3. Actions: IconButton, Link (**done**, with Tabs, Chip and Banner, section 7). Inputs on the existing primitives: TextInput, TextArea (**done**, section 8).
4. Feedback: Spinner, Progress, Badge, EmptyState (**done**). Media and data: Image, List (**done**; Image is the intrinsic `<Image>`). Tooltip (**done**, ADR-081).
5. Select, once its popup is decided (section 4).
6. The Settings starter template (**started**: [`samples/settings`](../../samples/settings/README.md), `gallery --page settings`, goldens `settings_*`; its gap list is the README's), assembled from the above (option C's artifact). It is built
   incrementally as soon as step 2 exists, so the set is measured, not guessed.

Each component lands as one component per issue (a phase 3 input per PR), with the ADR-047 item 10
definition of done and the parity page from the farm plan.

## 4. Owner-gated items

| # | Question | Why it is not decided here |
|---|---|---|
| 1 | Option C (template defines the set) or option B (the 23-component list) as the V1 contract | The issue asks the owner; scope changes of V1 are an ADR amendment, not a silent spec edit. |
| 2 | The ADR-032 amendment text and the `AGENTS.md` library line, once 1 is answered | They must name the set; edited after the owner picks, in the same PR as the template. |
| 3 | ~~Whether Grid stays in V1~~ | Resolved: Grid stays in V1 (#214); Grid is built (#1430). |
| 4 | Select's popup model: a dedicated listbox on the overlay host, or the native menu where one exists | Needs the non-modal focus and surface rules of #305 first. Select is the one V1 input not started for that reason. |
| 5 | Whether a Radio group is V1 or V1.1 | It is built; the question is only whether it gates the exit. |

## 5. What this slice changed

- Components: `Switch`, `Checkbox`, `Radio`, `RadioGroup` in `packages/tessera-ui/`, with
  `switch.css`, `checkbox.css` and `radio.css` (theme tokens only).
- Contract: controlled when first built (a callback prop carried no payload). Since #1048 `Switch` and
  `Checkbox` are uncontrolled by default (`defaultChecked`, own state) and controlled with
  `controlled` plus `checked`; both report `onChange(checked: bool)` (scalar payload, #1069) and the
  payload-free `onToggle`. `<input type="checkbox">` sets `controlled` when `checked` is written and
  takes `defaultChecked`. `Radio` stays controlled (`onSelect`): a group value needs state shared by
  siblings. Keyboard activation is the runtime's: `ClickSynthesizer`
  clicks a focused `switch` (Space, Enter), `checkbox` and `radio` (Space) as it does a `button`
  (#1035), so the components carry no `onKeyDown`.
- Gallery: the `controls` page with goldens per theme and right-to-left
  (`tests/golden/gallery/controls_*.png`), a headless interaction test through the real
  `InputRouter`, and style and lowering checks.
- Radio roving (#1035): `RadioGroup` is a `focusGroup="both"`, so its radios are one Tab stop and the
  arrows move focus (skipping `aria-disabled` items, wrapping); `InputRouter` then clicks the radio an
  arrow landed on, so selection follows focus (Home/End only move). No group state in a component.
- Parity twin (#1035): `tools/parity/controls.html` against `gallery --page controls`
  (`parity_gate.py --page controls --width 640 --height 360`): structure difference 0.10 %, pixels
  2.83 % (lavapipe vs Chromium, Plex). Not done: Select (section 6).

### Radio group state and fluid bars (#1166, #1167, tag m5-radio1166)

- `RadioOptions` (`packages/tessera-ui/RadioOptions.tsx`) is the uncontrolled radio group. A slot
  child cannot read its group (component-model-v1 has no context), so the group renders one
  `Radio` with a `<Text>` child per `options` entry and owns the selection (the slot-less
  `RadioOption` of the first cut is gone: #1176 added slot children in list templates and #1196
  lets the `onSelect` handler read the list index):
  `defaultValue`, or `value` with `controlled`, plus `onChange(value: int)`. The value is the
  1-based option position (0 = none; a negative prop default is not a literal) because
  `callback<string>` landed later (#1091); a string-valued form of this control is not built. `RadioGroup` stays
  the slot form for a caller that keeps its own value. Gallery: `tags` page, headless test in
  `samples/gallery/tags_runtime_tests.cpp`.
- `ProgressBar` and `Meter` tracks are `width: 100%` (were 240 px) and fill their container; a
  caller that wants a fixed bar wraps it in a sized `View`. The bars are
  `width: 100%` down the wrapper chain (the `Progress` primitive gained an optional `className`, so
  the styled wrappers `tprg`/`tmtr-box` can size the node; a bare wrapper is shrink-to-fit and a
  percentage track under it collapses to zero). Goldens that show a bar were re-taken
  from lavapipe.

### Display slice (#240, tag m5-lib3)

- Components: `Badge`, `Divider`, `Card`, `Avatar` (initials; the photo variant waits for `Image`),
  `Skeleton` and `Spinner`, each with its own `<name>.css` (theme tokens only, parts `tbdg`, `tdiv`,
  `tcard`, `tav`, `tsk`, `tspn`). They are presentational: no state and no callbacks.
- Accessibility: none is a control and none is focusable. `Avatar` is a named `img`; `Spinner` is a
  named `progressbar` with no `aria-valuenow` (indeterminate); `Divider` and `Skeleton` are hidden
  `presentation` boxes (the engine has no `separator` role); `Badge` and `Card` carry no role.
- Motion: `Skeleton` and `Spinner` are static for now. A `@keyframes` rule anywhere in the shared
  library sheet changes `gallery_golden_form_plan_mid` (a transition golden), so the pulse and the
  turn wait for that engine fix ([#1068](https://github.com/thnak/Tessera/issues/1068)). The `Spinner` ring is one color: the engine draws
  one border color per box.
- Gallery: the `display` page, goldens per theme and right-to-left
  (`tests/golden/gallery/display_*.png`), `gallery_display_runtime` (roles, names, hidden boxes) and
  `library_controls_style` (tokens, rules). Chrome twin: `tools/parity/display.html` (#1083).
  `Tabs` polish landed (#1077) and the field polish is in section 8 (#1083).

### Foundations slice (#240, tag m5-lib5)

- `VisuallyHidden` (`visually-hidden.css`, part `tvh`): a 1 px clipped, transparent box that keeps its
  text in the accessibility tree (no role, not hidden, not focusable). Heading, Spacer and Stack are
  #1063's (`layout.css`); this slice adds Heading and Stack to the gallery. Spacer was left off the page until the
  host box fix (`Spacer`/`Stack` type selectors in `layout.css`, #1083): the host sizes to its content, so the
  inner `flex-grow` never reached the Stack. The Settings starter now uses it (footer row).
- Text decision: a library `Text` would shadow the intrinsic `<Text>` in every TSX file, so `Text`
  stays the intrinsic and typography is `Heading` levels plus the theme's body and label tokens.
- #1063 completion: Heading, Divider, Spacer, Card and Stack have specs under
  `docs/specs/components/`, the Settings starter consumes them (its goldens are `settings_*`), and
  the ProgressBar track fills its container since #1167. Lowering, source and CSS checks are
  `library_stage1`, `library_controls_style` and `gallery_settings_runtime` / `gallery_foundations_runtime`.
- Gallery: the `foundations` page, goldens per theme and right-to-left
  (`tests/golden/gallery/foundations_*.png`), `gallery_foundations_runtime` (heading levels, kept
  text, class parts) and `library_controls_style`. Spacer is on the page and in the twin
  since #1083. Not done: TextInput inside `Field`, blocked on the `onValidate` payload rule
  (#1064/#1091). ScrollView is covered by `ScrollableArea` (#1407), Image is the intrinsic `<Image>`,
  List is built (section 8), TextArea polish landed (#1083), Tooltip is built, and the Chrome twins
  are `tools/parity/foundations.html` (#1371; Spacer, #1083) and `tools/parity/display.html`
  (#1083).

## 6. Select: decision note (#1035)

Select stays unbuilt: its popup rides on #305, which is open. The recommendation for the owner (item 4
of section 4) is the **listbox on the overlay host**, not the native menu: the native menu does not
exist on Linux or in the Wasm preview, so it would fork the component per platform, while the overlay
host is the one popup path that runs everywhere and is already goldened. What the host still lacks,
all listed in #305, and what Select needs before code starts:

1. A way to open an overlay from TSX and to name the anchor, so the trigger button can place the list:
   proposed in [overlay-lowering.md](overlay-lowering.md) (ADR-081: a declarative `<Overlay>` with a
   `ref` anchor; the engine `OverlayBinding` is built, the compiler slice is owner-gated).
2. The non-modal `FocusPolicy` hook: focus moves to the selected option on open and returns to the
   trigger on close, with arrows roving the options (the `focusGroup` of #1035 already does the
   roving and skips `aria-disabled` options) and Escape dismissing.
3. `aria-live` in the a11y tree builder (done, `A11yNode::live`); the selection change sets it.

The trigger is a `button` with `aria-haspopup="listbox"`; the options are `option` nodes, so the
keyboard click synthesis added here (role-driven) extends to them with one more role.

## 7. Tabs, IconButton, Link, Chip, Banner and EmptyState (#240)

- Components in `packages/tessera-ui/`: `Tabs`, `Tab`, `TabPanel` (`tabs.css`), `IconButton`
  (`iconbutton.css`), `Link` (`link.css`), `Chip` (`chip.css`), `Banner` (`banner.css`) and
  `EmptyState` (`empty-state.css`); theme tokens only, one style test (`library_controls_style`).
- Same contract as Switch and Checkbox: controlled (`selected`, `onSelect`, `onToggle`), a required
  accessible `label`, `aria-disabled`, and a disabled control never calls its callback. An
  `IconButton` is named by `label`, its glyph is decorative.
- Roles: `tablist`/`tab`/`tabpanel`; `button`; `link` (Enter follows, Space does not); a Chip is a
  `checkbox` (Space toggles; `removable` adds a sibling `button` named `removeLabel` that calls
  `onRemove`, #1077); a Banner's message is an `alert` with `aria-live="assertive"` for `warning`
  and `danger` and a `status` (`polite`) for `info` and `success`, chosen by a conditional role and
  `aria-live` expression; an EmptyState is a `status`. `role`, `aria-live` and `focusGroup` accept
  runtime expressions applied as dynamic metadata (a condition cannot be two static branches over
  one Children slot), and a Banner uses that rather than a second slot-free path.
- Runtime: `Tabs` is a `focusGroup` of its `orientation` axis (`horizontal` by default; `vertical`
  adds `aria-orientation="vertical"` and stacks the strip through `ttabs-vertical`), so one Tab stop
  and the arrows of the axis rove (skipping `aria-disabled` tabs); `InputRouter` now clicks the
  `tab` an arrow landed on as it does a `radio` (automatic activation, Home/End only move), and
  Space and Enter click a focused `tab` (`ClickSynthesizer`). `focusGroup` joins `role`/`aria-*` as
  dynamic metadata in generated C++ and the preview, with an unknown expression value acting as
  `"both"`.
- Gallery: the `widgets` page (horizontal and vertical Tabs, warning/danger/success Banners and the
  removable Chip) with goldens per theme and right-to-left
  (`tests/golden/gallery/widgets_*.png`) and `gallery_widgets_runtime`, a headless test through the
  real `InputRouter`.
- Parity twin (#1035): `tools/parity/widgets.html` against `gallery --page widgets`
  (`parity_gate.py --page widgets --width 640 --height 760`), plain CSS like `controls` and
  `foundations`.
- Not done: a Banner action slot beyond the Dismiss button.

## 8. TextField, TextAreaField, List and ListItem (#240, #1083)

- Components in `packages/tessera-ui/`: `TextField` and `TextAreaField` (`textfield.css`), `List` and
  `ListItem` (`list.css`); theme tokens only, rows in `library_controls_style`. The intrinsic names
  `TextInput` and `TextArea` are reserved by the schema, so the library components are `TextField` and
  `TextAreaField`.
- Contract: a required accessible `label`, `defaultValue`, `helper`, `error`, `required`, `disabled`,
  `rows` (TextAreaField), `onFocus`/`onBlur` and a payload-free `onChange`. `TextField` also forwards
  a payload-free `onSubmit`, dispatched on Enter (issue #1246): the field is single-line, so Enter
  submits rather than inserting a line break, and the editor's last free event slot carries it.
  `onFocus`/`onBlur` are bound on the root `ttf` box instead (issue #1083): `Focus`/`Blur` bindings
  bubble from the input, so the editor's event slots stay free for `onChange` and `onSubmit`. The field keeps its
  text in its own state, because a string is not a callback payload
  ([#1091](https://github.com/thnak/Tessera/issues/1091)).
  A disabled field is `aria-disabled`, so the runtime skips it. A non-empty `error` is rendered as text
  below the field and turns the border to the danger color.
- Not composed on `Field`: its required `onValidate` payload prop cannot be supplied outside a `Form`
  (#1064). Both compose `FieldLabel` and `FieldStatus` instead (#1386), whose lines land directly in
  the field container (ADR-133), so the label, helper and error tree is the one `Field` builds.
- Engine (the changes): the generated editor of a `TextArea` is told it is multi-line
  (`set_multiline(true)`), so Enter inserts a line break; `readOnly` reaches the editor
  ([#1090](https://github.com/thnak/Tessera/issues/1090)); `rows` applies an inline `min-height`
  ([#1252](https://github.com/thnak/Tessera/issues/1252)); and `placeholder` is painted at half
  alpha while empty ([#1101](https://github.com/thnak/Tessera/issues/1101)). A controlled field has
  one free event slot (six go to the text runtime, one to `TextChange`), which `onSubmit` uses on
  the single-line `TextField`; the library fields forward `onFocus`/`onBlur` on the root box, so the
  input keeps only its own slots, and the focus ring is `:focus-visible` on the input.
- `List` is a named `list`, `ListItem` a `listitem` with a visual `selected` highlight (an accent edge
  and a raised surface). It is not a control and has no roving focus or virtualization: roving focus
  waits for the listbox model of Select ([#305](https://github.com/thnak/Tessera/issues/305)) and
  virtualization is the VirtualList engine's.
- Gallery: the `inputs` page with goldens per theme and right-to-left
  (`tests/golden/gallery/inputs_*.png`) and `gallery_inputs_runtime`, a headless test through the real
  `InputRouter` (typing, the field's buffer, the caller's `onChange`, Enter in a text area, roles and
  names).
- Specs: [List](../specs/components/List.md), [ListItem](../specs/components/ListItem.md),
  [TextField](../specs/components/TextField.md) and
  [TextAreaField](../specs/components/TextAreaField.md) (#1083).
- Not done: PasswordInput, SearchInput and NumberInput (V1.1 under the fallback), an inputs parity
  twin, a controlled `value`/string callback payload
  ([#1091](https://github.com/thnak/Tessera/issues/1091)) and `Field` composition
  ([#1064](https://github.com/thnak/Tessera/issues/1064)). Spacer's host fix (#1083), `ScrollView` as
  `ScrollableArea` (#1407), the intrinsic Image, Tooltip (ADR-081) and the field focus/blur polish
  (#1083) are done.

## 9. Coverage of the ADR-064 catalogue (2026-12-01)

The 28 foundational components of [ADR-064](../../decisions/ADR-064-astryx-style-component-system.md)
item 3, matched by name against `packages/tessera-ui/`. Matches are by file name; a component not found
by name may exist under another one.

| Tier | Built | Not built |
|---|---|---|
| 0 infrastructure | VisuallyHidden; theme scope ([theme-scoping.md](theme-scoping.md)); `useFocusTrap` | Layer host for library overlays, size context |
| 1 primitives | Heading, Icon, Stack, Divider, Spinner, Badge, StatusDot, ScrollableArea, Card, Link, Kbd, Code (Text is a built-in tag) | `useScrollableArea` (not a separate hook: the engine owns the thumb, see [components/ScrollableArea.md](../specs/components/ScrollableArea.md)) |
| 2 overlay base | Tooltip, Popover (`Tooltip.tsx`, `Popover.tsx`) | |
| 3 controls | Button, IconButton, Indicator, Checkbox, CheckboxList, RadioGroup/RadioOptions, Switch, ProgressBar | |
| 4 field stack | Field, TextField, TextAreaField, Form, FieldLabel, FieldStatus (multi-root components, [ADR-133](../../decisions/ADR-133-multi-root-components.md); the three fields compose them and keep their trees and the `field-label`/`field-status` parts) | |
| 5 collections | List, ListItem, Item (`row` form, [spec](../specs/components/Item.md)) | Selector (#1035), DropdownMenu |
| 6 composites | Tabs/Tab/TabPanel, Banner, EmptyState, Dialog, AlertDialog | Toast (#1052), Table, Layout, Section |

Beyond the catalogue: Avatar, Chip, Meter, Range, Skeleton, Sparkline, Details, SafeArea, Spacer, Kbd,
Code and the
chart set. Component specs under `docs/specs/components/` exist for the built components (Button, Icon,
Heading, Divider, Spacer, Card, Stack, StatusDot, Indicator, CheckboxList, ScrollableArea, Item,
TextField, TextAreaField, List, ListItem, Tooltip, Dialog, AlertDialog) plus draft ones ahead of their implementation (Selector,
DropdownMenu, Toast, Lottie) — the design contract a component is tested against
once it lands. The twelve core behavior hooks have specs and are closed
(#624-#635); the hooks that need an engine feature (`useAnimator`, ...) are not
started. `useScrollableArea` is not one of them: the engine paints and drives the overlay thumb, so
`ScrollableArea` needs no hook.

This section tracks the 28-component V1 set. The complete Astryx catalogue — 169 public components
across the twelve families, each with its named anatomy and Tessera mapping — is
[`component-catalogue/`](component-catalogue/README.md).
