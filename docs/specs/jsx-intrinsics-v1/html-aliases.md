# Lowercase HTML tags and attributes (normative mapping)

Part of [`jsx-intrinsics-v1`](README.md). Decision: [ADR-039](../../../decisions/ADR-039-lowercase-html-tags-accepted.md).
This page is the only definition of the mapping; the data form is in
[`machine-readable.md`](machine-readable.md) section 3, and the table below is generated from or checked
against it.

## 1. Rules

1. A lowercase tag in section 2 resolves to the listed intrinsic. A lowercase tag in section 5, or in
   neither table, is `TESSERA_JSX_SUBSET_HTML_TAG`; the message names the tag, the suggestion is the
   `Alternative` text of section 5, or "use an intrinsic such as `<View>` or `<Text>`" when the tag is
   unknown. Component names stay uppercase (`TESSERA_JSX_SUBSET_COMPONENT_NAME`), so there is no collision.
2. **The alias adds no style of its own.** Its look comes from the user-agent stylesheet
   ([ADR-063](../../../decisions/ADR-063-browser-matching-user-agent-defaults.md),
   [`ua-audit.md`](../../reference/ua-audit.md)), which reproduces the browser defaults (`h1` large and bold, `div` a block, `ul` and `figure` indented, `code` 13px, an `a` with an `href` blue and underlined) and is overridden by any author rule.
   The one exception is the inline-emphasis group of section 2 (`b`, `strong`, `i`, `em`, `code`,
   and the ADR-059 group A tags `u`, `s`, `small`, `mark`, `kbd`, `sub`, `sup`, `cite`, `pre`):
   those tags inject only the run style that names their meaning, because a span with no visual
   difference would make the tag meaningless. The injected style is a default: an explicit
   `className`/`style` of the same property wins, and the non-metric rule of
   [`elements-basic.md`](elements-basic.md) section 2.1 still applies.
3. After resolution the element is the intrinsic: its prop table, children rule, constraints and event
   table in [`elements-basic.md`](elements-basic.md) / [`elements-other.md`](elements-other.md) apply,
   plus the HTML attribute rewrites of section 3. Attribute names use React spelling (`readOnly`,
   `maxLength`, `autoComplete`), never HTML spelling (`readonly`, `maxlength`).
4. Rewrites apply only to elements written with a lowercase tag. A capitalized intrinsic accepts only
   its own table (`<TextInput type="password">` is `TESSERA_JSX_SUBSET_UNKNOWN_PROP`).
5. Injected props are defaults: an explicit attribute of the same name wins (for example an explicit
   `role` on `li`).
6. The closing tag must match the opening tag as written (`<div></div>`, not `<div></View>`).
7. Resolution runs in analysis; the AST keeps the tag as written; the IR node `source` is the span of
   the element as written. Diagnostics point at the original attribute or tag.
9. **The tag is kept for selectors.** Every alias also injects `tag` (the tag as written, `h1`, `p`, `a`, ...), so a type selector matches it as well as the carrier: a global `h1 { margin: 8px 0 }` styles the heading, and `p`, `a`, `ul`, `li` work the same way, as in a React + Vite project (issue #610). The carrier (`Text`, `View`, `Button`) still matches too. An explicit `tag` wins like any injected prop.
10. **The reserved class `tsr-<tag>`** (ADR-059 section 2, issue #1211). A node resolved from a lowercase tag also carries the class `tsr-<tag>` (`tsr-h1`, `tsr-p`), placed first in its `className`, so a stylesheet can write `.tsr-h1 { }` the way a browser's user-agent sheet targets a tag. A literal `className` is extended at compile time (`"tsr-p lead"`); a dynamic one is prefixed by a string concatenation. An intrinsic written as `Text` or `View` gets none. The `tsr-` prefix is reserved: an author `className` literal with a `tsr-` token is `TESSERA_JSX_RESERVED_CLASS`, and a `*.module.css` `.tsr-*` selector is neither scoped nor exported, so it matches the compiler's class.
8. Event props follow the intrinsic's table. React names that the table lacks (`onMouseDown`,
   `onDoubleClick`, `onInput`, `onKeyPress`, ...) are `TESSERA_JSX_SUBSET_UNKNOWN_PROP` with a
   suggestion where one exists (`onMouseDown` to `onPointerDown`, `onInput` to `onChange`) [Q21].

## 2. Tag table

| HTML tag | Intrinsic | Injected | Status | Notes |
|---|---|---|---|---|
| `div`, `section`, `article`, `main`, `header`, `footer`, `nav`, `aside`, `figure` | `View` | - | mapped | Landmark roles are not in the accessibility role list, so none is injected |
| `ul`, `ol` | `View` | `role="list"` | mapped | The user-agent sheet gives the list its marker type (`disc`, `circle`, `square` by depth; `decimal` for `ol`); the items draw it ([`list-style.md`](../../design/list-style.md)). `ol start` and `reversed` become `aria-start` and `aria-reversed` (section 3.7) |
| `menu` | `View` | `role="menu"` | mapped | A browser `<menu>` is an inline list of commands, styled like `ul` by the user-agent sheet; items are `role="menuitem"` rows. It is **not** the library `Menu` button (section 3.8): an inline popup is a `Menu`/`Popover` component over `<Overlay>` (issue #1210) |
| `p` | `Text` | `role="paragraph"` | mapped | the role lets the user-agent sheet give it a margin ([`ua-audit.md`](../../reference/ua-audit.md)) |
| `li` | `View` | `role="listitem"` | mapped | Draws the inherited `list-style-type` marker outside its box, or inside the first line of its first `Text` for `list-style-position: inside` ([`list-style-inside.md`](../../design/list-style-inside.md)); numbered by position among the list's items, moved by `ol start`/`reversed` and reset by `value` (section 3.7) |
| `span`, `figcaption` | `Text` | - | mapped | As a child of `Text`, `span` is an inline span ([`elements-basic.md`](elements-basic.md) section 2.1) |
| `label` | `Text` | - | mapped | `htmlFor` (a string or an expression) becomes `aria-for`: a click focuses the control with that `id` and activates it (section 3.5). As an inline span it forwards the same way (section 3.5) |
| `b`, `strong` | `Text` | `style.font-weight: 700` | mapped | Inline span inside `Text`; the injected weight is a default, not a wrapper style |
| `i`, `em` | `Text` | `style.font-style: italic` | mapped | Inline span inside `Text`; default style as for `b` |
| `code` | `Text` | `style.font-family: monospace` | mapped | Inline span inside `Text`; a span keeps the paragraph's family, so the family is recorded but changes no metrics |
| `h1`, `h2`, `h3`, `h4`, `h5`, `h6` | `Text` | `role="heading"`, `aria-level="1"`-`"6"` | mapped | The level is `aria-level`; the user-agent sheet sizes it ([ua-audit.md](../../reference/ua-audit.md)); not an inline span |
| `a` | `Text` | `role="link"` | mapped | `href` is an absolute route path or a URL (section 3.5). As a child of `Text` it is an inline span: `onClick` and a static `href` work (section 3.5) |
| `button` | `Button` | - | mapped | `type` rule in section 3.1 |
| `input` | `TextInput` | by `type` | mapped | Section 3.2; `type="checkbox"`, `"radio"` and `"range"` lower onto library components (section 3.8) |
| `textarea` | `TextArea` | - | mapped | Section 3.3 |
| `img` | `Image` | - | mapped | Section 3.4 |
| `u` | `Text` | `style.text-decoration-line: underline` | mapped | Inline span inside `Text` ([`text-decoration.md`](../../design/text-decoration.md)) |
| `s` | `Text` | `style.text-decoration-line: line-through` | mapped | Inline span inside `Text` |
| `mark` | `Text` | `style.background-color: #ffff00`, `style.color: #000000` | mapped | Inline span inside `Text`; the span fills its run's line box |
| `kbd` | `Text` | `style.font-family: monospace` | mapped | Inline span inside `Text`; family recorded, no metric change (as `code`) |
| `cite` | `Text` | `style.font-style: italic` | mapped | Inline span inside `Text` |
| `abbr` | `Text` | - | mapped | Inline span inside `Text`; `title` is `HTML_ATTR`, so there is no dotted underline |
| `q` | `Text` | - | mapped | Lowering wraps the children in U+201C and U+201D, the quotes a browser generates for `en` |
| `sub`, `sup` | `Text` | `style.vertical-align: sub` / `super`, `style.font-size: 0.83em` | mapped | Inline span inside `Text`: the run is shifted and measured and drawn at 0.83 of the paragraph size ([`inline-size-runs.md`](../../design/inline-size-runs.md)); the line box stays the paragraph's |
| `small` | `Text` | `style.font-size: 0.83em` | mapped | Inline span inside `Text`, measured and drawn at 0.83 of the paragraph size (as `sub`) |
| `br` | `Text` | - | mapped | Void (`TESSERA_IR_UNSUPPORTED` with children). Inside a `Text` it is a span whose text is a line feed, a forced break that survives `white-space: normal`; written as a node of its own it is an empty `Text` |
| `hr` | `View` | - | mapped | Void. The user-agent sheet draws a zero-height box with a dark top and light bottom 1px edge and a `0.5em` margin, as Chrome's inset rule |
| `pre` | `Text` | `style.white-space: pre`, `style.font-family: monospace` | mapped | The user-agent sheet makes it a block with a `1em` vertical margin. Newlines come from a string expression or a span's static text |
| `blockquote` | `View` | - | mapped | The user-agent sheet gives it `margin: 1em 40px` |
| `table` | `View` | `role="table"` | mapped | The user-agent sheet makes it `display: table` (`border-spacing: 2px`, shrink-to-fit); a table engine lays out the tree below it ([`table-layout.md`](../../design/table-layout.md), ADR-079): auto and fixed layout, `border-spacing`, `border-collapse` with per-edge priority, captions outside the border, an anonymous table around stray `table-*` boxes. The table interfaces of the a11y bridges are tracked in #1049 |
| `thead`, `tbody`, `tfoot` | `View` | `role="rowgroup"` | mapped | `display: table-header-group`, `table-row-group`, `table-footer-group`; the first `thead` shows above and the first `tfoot` below every body |
| `tr` | `View` | `role="row"` | mapped | `display: table-row` |
| `td` | `View` | `role="cell"` | mapped | `display: table-cell`, 1px padding; `colSpan` and `rowSpan` become `aria-colspan` and `aria-rowspan` (section 3.10). Write text in a `span`, as for `li` |
| `th` | `View` | `role="columnheader"` | mapped | As `td`, bold and centred; `scope="row"` is a row header (`role="rowheader"`), `col`/`colgroup`/`rowgroup`/`auto` are accepted, any other value is `HTML_ATTR` |
| `caption` | `View` | - | mapped | `display: table-caption`; `caption-side` puts it above or below the grid |
| `colgroup`, `col` | `View` | - | mapped | `display: table-column-group` / `table-column`; take no space; `span` becomes `aria-colspan`; a `width` sizes the column |
| `progress`, `meter`, `details`, `summary` | `View` (carrier for the typings) | - | mapped | Lower onto the library `ProgressBar`, `Meter` and `Details` (section 3.8); `summary` only as a child of `details` |
| `dialog` | `View` (carrier for the typings) | - | mapped | Lowers onto the library `Dialog` as a modal (section 3.8, ADR-081): `open` controls it, `aria-label` becomes its `title`, `onClose` runs on Escape, Back and the close button; a press outside does not dismiss |
| `svg`, `g`, `circle`, `rect`, `line`, `polyline`, `polygon`, `ellipse`, `path`, `defs`, `use` | `Path` (or a `View` of `Path` layers) | - | mapped | Written inside an `<svg viewBox>` and folded by the front-end rewrite (section 5.1, #545/#1159); outside an `<svg>` it is `TESSERA_JSX_SUBSET_HTML_TAG` |
| `text` | `Text` (a positioned child of the `<svg>` `View`) | - | mapped | Written inside an `<svg viewBox>` and rewritten to a positioned host `Text` with `baselineOffset` (section 5.1, #1159); outside an `<svg>` it is `TESSERA_JSX_SUBSET_HTML_TAG` |
| `picture`, `source` | `Image` | - | partial | Rewritten to the `<img>` with structured `sources` groups (section 5.1, #1299); `source` is only valid inside a `picture` (or `<video>`/`<audio>`, section 3.9). Approximated: `TESSERA_JSX_HTML_APPROX` |
| `video`, `audio` | `Video`, `AudioPlayer` | - | mapped | Lower onto the media components (section 3.9, #1793); `src` or `<source>` children fill `media_sources` |

The emphasis rows inject a **default run style**, not a wrapper element style: a user `className` or
`style` of the same property wins, and only the properties of [`elements-basic.md`](elements-basic.md)
section 2.1 are accepted on a span. The `p`, `label`, `figcaption` and heading aliases are block-ish in
a browser but are plain `Text` nodes here (no default style, no inline-span default): only a child of
`Text` becomes an inline span.

### 2.1 Document tags (issue #1209)

`html`, `head`, `body`, `meta`, `link` and `base` are the `ignored` rows of [ADR-059](../../../decisions/ADR-059-html-tags-supported-not-rejected.md) section 1: accepted, no target, no node. Lowering reports `TESSERA_JSX_HTML_DOCUMENT_TAG` (warning, once per element, pointing at the tag name) and splices the element's children where it stood, as it does for `StrictMode`. Their attributes are not read. A component root of `<html><body><View/></body></html>` lowers to the `View`.

## 3. Attribute rewrites

Attributes not mentioned here follow the intrinsic's table unchanged. An HTML attribute that has no
V1 meaning is `TESSERA_JSX_SUBSET_HTML_ATTR` with the alternative in the table; the same code applies
to attributes that exist on no intrinsic (`class`, `accessKey`, ...).

### 3.1 All aliases and `button`

| Attribute | Result |
|---|---|
| `className`, `style`, `id`, `key`, `ref`, `role`, `aria-*`, event props | unchanged (common table) |
| `class` | `HTML_ATTR`: write `className` |
| `accessKey`, `title`, `lang`, `dir`, `draggable`, `contentEditable`, `data-*` | `HTML_ATTR`: no V1 meaning; `title` is not a tooltip (use the overlay service or `aria-label`) |
| `hidden` | `HTML_ATTR`: use `{cond && <X />}` or `style={{ display: "none" }}` |
| `popover`, `popovertarget`, `popovertargetaction`, `showPopover`, `hidePopover`, `togglePopover` | `HTML_ATTR` on every element, alias or intrinsic (issue #1210): Tessera has no top layer; use the library `Popover` (or `Menu`) component over `<Overlay>` |
| `button type="button"` | accepted, dropped |
| `button type="submit"` or `"reset"` | the click runs the enclosing `form`'s submit or reset (section 3.8); outside a `form` it is a codegen error, with `onClick` beside it `TESSERA_IR_UNSUPPORTED`; any other `type` is `HTML_ATTR` |
| `disabled` | unchanged (`props.disabled`) |

### 3.2 `input` (to `TextInput`)

`type` must be a string literal (`TESSERA_JSX_PROP_NOT_LITERAL`) and is removed; it injects:

| `type` | Injected on `TextInput` | Note |
|---|---|---|
| absent, `"text"` | - | |
| `"password"` | `secure` | |
| `"email"`, `"tel"`, `"url"`, `"search"` | `inputMode` of the same name | No validation |
| `"number"` | `inputMode="numeric"` | The value stays a `string`; no number parsing, no min/max/step ([Q26]) |
| `"checkbox"`, `"radio"`, `"range"` | the library `Checkbox`, `Radio`, `Range`, not a `TextInput` | Section 3.8 |
| `date`, `time`, `file` | a library component, section 3.8 | |
| anything else (`color`, `hidden`, `submit`, `button`, `reset`, ...) | none: `TESSERA_JSX_SUBSET_HTML_INPUT_TYPE` | `submit`/`button`: `<Button>` |

| Attribute | Result |
|---|---|
| `value`, `defaultValue`, `placeholder`, `readOnly`, `disabled`, `maxLength`, `inputMode` | unchanged |
| `autoComplete` | renamed `autofill`; `"off"` is dropped; tokens `email`, `username`, `current-password`, `new-password`, `one-time-code`, `name`, `tel`, `street-address`, `postal-code` pass; any other token is `HTML_ATTR` [Q19] |
| `onChange` | unchanged; payload per [`common-and-events.md`](common-and-events.md) section 2 |
| `checked`, `defaultChecked`, `min`, `max`, `step`, `minLength`, `multiple`, `accept`, `list`, `form`, `size` | `HTML_ATTR` (form and validation belong to the library `Form`/`Field`, [`forms-and-validation-v1.md`](../forms-and-validation-v1.md)) |
| `name`, `required`, `pattern` | inside a `<form>`, a `label` + `input name` pair lowers onto a synthesized library `Field` (section 5.3 of [`forms-and-validation-v1.md`](../forms-and-validation-v1.md), #1140 item 1): `name`/`required` ride the `Field`, `pattern` becomes its glob validator; unpaired or outside a `form` they are `HTML_ATTR` |
| `autoFocus`, `spellCheck`, `autoCapitalize`, `autoCorrect` | `HTML_ATTR`: not in V1 on inputs; `autoFocus` is available on a focusable `View` |

### 3.3 `textarea` (to `TextArea`)

| Attribute | Result |
|---|---|
| `value`, `defaultValue`, `placeholder`, `readOnly`, `disabled`, `maxLength`, `rows`, `onChange` | unchanged |
| `wrap` | `"soft"` becomes `"word"`, `"off"` becomes `"none"`, `"hard"` is `HTML_ATTR` |
| `cols` | `HTML_ATTR`: set a width in `style` |
| children text (`<textarea>x</textarea>`) | `TESSERA_JSX_CHILDREN_NOT_ALLOWED`: use `defaultValue` |

### 3.4 `img` (to `Image`)

| Attribute | Result |
|---|---|
| `src`, `alt` | unchanged; same rules as `Image` (project-relative literal path, `alt` required; a non-empty `alt` becomes `aria-label`, `alt=""` becomes `role="presentation"`) |
| `width`, `height` | becomes `style.width` / `style.height`: a number or numeric string is dp, a string with a unit keeps it. Together with the same key in `style` it is `TESSERA_JSX_PROP_CONFLICT` |
| `srcSet` | kept; a responsive candidate list (`url 1x, url2 2x` or `url Nw,...`), lowered to `Image`'s `sources` (#1299) |
| `sizes` | kept; the layout width for a `w` `srcSet`, lowered to `Image`'s `sources.sizes` (#1299). With an `x` list it is `TESSERA_CODEGEN_UNSUPPORTED` |
| `sources` | written by the `<picture>` rewrite (section 5.1), not authored: a structured priority-group list (ADR-092, #1299) |
| `onLoad`, `onError` | lower to the `Image` load-outcome events (#1358, ADR-098): `onLoad` takes the winning candidate index, `onError` no payload, one call per resolved selection |
| `loading` | the literal `"eager"` (default) or `"lazy"`; `"lazy"` starts fetch, decode and upload when the node first meets the viewport, `"eager"` at mount. Any other value is a codegen error. The remaining lazy-image behavior (dwell, budgets, caches) is ADR-121 decision 8 |
| `decoding`, `crossOrigin` | `HTML_ATTR` (no V1 meaning) |

### 3.5 `a` and `label`

`a` takes `onClick`, the common attributes and:

| Attribute | Result |
|---|---|
| `href` | a non-empty string literal of at most 2048 bytes (`kMaxShellUrlBytes`; the `aria-href` pair is the one aria value with that cap, every other pair keeps 128, and a longer literal is `TESSERA_IR_UNSUPPORTED`, never truncated) or an expression (`href={url}`, state, a prop or a template), renamed `aria-href`. An expression rides the dynamic metadata table like `aria-label={x}`: the generated component owns the string and re-applies it when it changes, and a value is kept whole up to `kMaxAriaHrefBytes` (2048). A node is also a Tab stop (`tabIndex={0}`) unless the author wrote one. Enter or a click follows it; Space does not |
| `target` | `"_self"` and `"_blank"` are accepted and dropped (an external URL always opens through the shell service); any other value is `HTML_ATTR` |
| `rel` | `noopener`, `noreferrer`, `noopener noreferrer`, `nofollow`, `external` are accepted and dropped; any other value is `HTML_ATTR` |
| `download` | `HTML_ATTR` |

What a followed link does is `appfw::LinkRouter` ([`link_router.hpp`](../../../include/tessera/appfw/link_router.hpp)),
installed as `InputRouter::set_link_handler`:

- A value that starts with `/` is an internal path: `NavController::push`. The route table validates it, an
  unresolvable path is `LinkOutcome::UnresolvedPath` and leaves the stack alone, and back restores the
  previous entry.
- A value with a scheme on the policy's allow list (`https`, `http`, `mailto`, `tel` by default) goes to
  `ShellService::submit_open_url` (`ShellCapability::OpenUrl`). Any other scheme (`javascript:`,
  `file:`, `data:`) is `LinkOutcome::SchemeNotOpened` and never reaches the shell.
- Empty, protocol-relative (`//host`), relative and over-long values are `Malformed`; a missing service or
  capability is `ServiceUnavailable`. Every outcome has a counter ([`LinkDiagnostics`]) and a detail that
  never repeats the URL.

`label htmlFor="id"` takes a non-empty string literal or an expression (`htmlFor={id}`, `useId()`), renamed `aria-for`. A click on the label (or on
anything inside it) focuses the first node whose `id` is that string and, when the control's own click is its
meaning (role `checkbox`, `radio`, `switch`, `button`, `link`, or a `Button`), activates it once with the
accessibility click source; a text field only takes focus. A missing id or a label that names itself does
nothing, and a forwarded click never forwards again.

As a child of `Text`, `a` is an inline span: the injected `role="link"` plus `onClick` make the run a
clickable, accessible link. `href` and `htmlFor` on a span are accepted: a span is a child scene node with its own run bounds, so a click on the run
resolves to it and the default action walks up from there. A link span is a Tab stop as a link node is (`tabIndex={0}`
unless the author wrote one), with its `:focus-visible` outline around the run, and `htmlFor` forwards to
the control as on a node. A dynamic `href={url}` works on a span as on a node (issue #1151).

### 3.6 Inline spans (`span`, `b`, `strong`, `i`, `em`, `code`, `a`, `u`, `s`, `small`, `mark`, `kbd`, `sub`, `sup`, `abbr`, `cite`, `q`, `br` inside `Text`)

Inside `Text` these tags accept the `Text` attribute set: `className`, `style`, `role`, the `aria-*`
attributes, `onClick` and `key`. `id` is accepted as common metadata. `ref`, `tabIndex`,
`autoFocus` and any event other than `onClick` are rejected on a span
(`TESSERA_JSX_SPAN_ATTRIBUTE`, suggestion: put them on the parent `Text`): a span is not a box; only a
link span takes `tabIndex` (section 3.5). No other attribute is rewritten; the `a` rewrites of section 3.5 still apply.
The span rules (static text, non-metric styles, hit testing, accessibility, limits) are
[`elements-basic.md`](elements-basic.md) section 2.1.

The same tags written outside `Text` remain plain `Text` elements (the emphasis defaults still
apply); only a `Text` child becomes an inline span.

### 3.7 `ol` and `li` numbering

`ol start={n}`, `ol reversed` and `li value={n}` rename to the `aria-start`, `aria-reversed` and
`aria-value` pairs the marker painter reads. The value is static: a bare flag, a string, or an integer
literal (`-2` included); `reversed` also takes `{true}`/`{false}`. Anything else is
`TESSERA_IR_UNSUPPORTED`. A dynamic value would need a metadata slot per item and is not in V1. The
counting rules are in [`list-style.md`](../../design/list-style.md) section 2.

### 3.8 Tags that lower onto library components (issue #1041, ADR-059 group E)

`input type="checkbox"|"radio"|"range"|"date"|"time"|"file"`, `select` (#1132, #1133), `progress`, `meter`, `details`, `form` (#1134) and `dialog` (#1052) resolve to a component of the library instead of an intrinsic ([`library_lowering.cpp`](../../../src/schema/src/library_lowering.cpp), `schema::find_library_lowering`). The file **imports the component under its library name** (`import { Checkbox } from "tessera-ui/Checkbox"`); a file without the import is `TESSERA_IR_UNRESOLVED` and the suggestion is the import line. The import is also how a project picks the styled component or its own. The `type` literal is dropped; every attribute below is rewritten onto a prop, and any other attribute (except `className`, `key`, `ref`, `automationId`) is `TESSERA_JSX_SUBSET_HTML_ATTR`.

| Tag | Component | Rewrites | Rejected |
|---|---|---|---|
| `input type="checkbox"` | `Checkbox` | `checked` (also sets `controlled`), `defaultChecked`, `disabled`; `onChange` to `onToggle`; `aria-label` to `label` | `name`, `required`, `form`, `value`, `autoFocus` |
| `input type="radio"` | `Radio` | `checked` to `selected`, `disabled`; `onChange` to `onSelect`; `aria-label` to `label` | as `checkbox` |
| `input type="range"` | `Range` | `defaultValue`, `min`, `max`, `step`, `disabled`, `value` (also sets `controlled`), `onChange`; `aria-label` to `label` | the form attributes (`name`, `required`, `form`, `autoFocus`) |
| `select` | `HtmlSelect` (over `Select`) | `value` (also sets `controlled`), `defaultValue`, `disabled`, `onChange`; `aria-label` to `label` (required); `option` children | `multiple`, `size`, the form attributes |
| `input type="date"` | `HtmlDateInput` (over `DatePicker`) | `value` (also sets `controlled`), `defaultValue`, `min`, `max`, `disabled`, `onChange`; `aria-label` to `label` (required) | `step`, the form attributes |
| `input type="time"` | `HtmlTimeInput` (over `TimePicker`) | as `date`, plus `step` (seconds) | the form attributes |
| `input type="file"` | `HtmlFileInput` (over `FileInput` with `manual`: the app runs its own picker) | `value` (the file name shown), `disabled`, `onClick` to `onBrowse`, `onChange`; `aria-label` to `label` (required) | `accept`, `multiple`, `capture`, the form attributes |
| `progress` | `ProgressBar` | `value`, `max`; `aria-label` to `label` | anything else |
| `meter` | `Meter` | `value`, `min`, `max`, `low`, `high`, `optimum`; `aria-label` to `label` | anything else |
| `details` | `Details` | `open` to `defaultOpen`; the first `<summary>` child is the `summary` prop | `name`, `onToggle` |
| `form` | `Form` | `onSubmit` (a handler with no parameter; it runs after a successful submit; the `(e) => { e.preventDefault(); ... }` idiom is accepted as the same payload-free handler, #1140) | `action`, `method`, `noValidate`, `name`, and the props of the library `Form` that are not HTML (`initial`, `validate`): use the TSX `Form` for those |
| `dialog` | `Dialog` | `open` (the controlled state; absent lowers to `false`, the browser's closed default), `onClose` (a payload-free handler), `aria-label` to `title` | `onCancel`, `aria-labelledby`, any other attribute; a missing `aria-label` is `TESSERA_IR_UNSUPPORTED` |

Values are integers (the primitives are `int`): `progress` and `meter` have no fractional value, and a `progress` without `max` has `max=100`, not 1 as in a browser. A callback attribute takes no parameter (`onChange={() => setOn(!on)}`), as every component callback does, except the `onChange` of `type="range"`: it takes the new `int` value, `onChange={(v) => setLevel(v)}` (the parameter needs no annotation; an annotation must be `int`); and the `onSubmit` of `form`: the React idiom `(e) => { e.preventDefault(); ... }` is the same payload-free handler, because a form never navigates (`preventDefault()` is a no-op there) — the parameter may be read only through that call, and any other read keeps the rejection (#1140 item 3, [`forms-and-validation-v1.md`](../forms-and-validation-v1.md) section 5.3). A written `value` makes the range controlled (the lowering sets `controlled`); without `value` it is uncontrolled and `defaultValue` seeds it. The `<summary>` of a `details` holds static text; a `summary` anywhere else, a `details` without one, or a summary with elements is `TESSERA_IR_UNSUPPORTED`. `form` and its `type="submit"|"reset"` buttons are specified in [`forms-and-validation-v1.md`](../forms-and-validation-v1.md) section 5.3. A `<dialog>` is the styled library `Dialog` in the modal layer ([`components/Dialog.md`](../components/Dialog.md)): `open` is still the only input that opens or closes (the caller clears it in `onClose`), Escape and Back dismiss and call `onClose`, a press outside does not dismiss, and the library `Dialog` supplies the scrim, inert base, focus trap and restore. `aria-label` names the dialog and becomes its visible `title`; without it the dialog is unnamed, so lowering rejects the element. The children are the body; `showModal()`/`close()` style imperative calls are not part of the subset, so a port writes the controlled `open` prop and the state it reads. The tag gets the library defaults (`md` size, the Close control, no footer); the other `Dialog` props (`description`, `size`, `flush`, labels and action callbacks) are not HTML attributes, so use the library `Dialog` for those. The styled components are in [`component-library.md`](../../design/component-library.md); the typings carry the attributes of every row (`checked?`, `min?`, `open?`, ...).

**Value-shaped controls** (`select`, `date`, `time`, `file`, #1132/#1133). Their values are strings, as in HTML, and their `onChange` reads as in React: `onChange={(e) => setX(e.target.value)}` (`e.currentTarget.value` too), `onChange={setX}`, or a handler of the component body with one parameter, passed by name. The front end turns the parameter into the value itself, so any other read of the event is `TESSERA_JSX_SUBSET_HTML_ATTR`. An `aria-label` is required (`TESSERA_IR_UNSUPPORTED` without it). Each adapter is imported like every component above (`import { HtmlSelect } from "tessera-ui/HtmlSelect"`).

- `select`: the children are `<option value disabled key>` with text content (the value is the text when there is no `value`), `list.map((x) => <option ...>)` with an expression body, and `cond && <option ...>`. Uncontrolled with no matching `defaultValue`, the first option is shown; a controlled `value` that names no option shows none. `optgroup`, `selected` and any other child are rejected.
- `date`: `"yyyy-mm-dd"`, `""` for none, also for `min` and `max`; the control is a calendar popup with a clear button, not typed segments.
- `time`: `"HH:MM"` or `"HH:MM:SS"`, `""` for none; a `step` that is not a multiple of 60 shows seconds.
- `file`: there is **no built-in picker and no `FileList`**. `onClick` runs the app's own picker (for example over `ShellService::open_file`), `value` is the name to show, and `onChange` is called with `""` when the user clears it; `e.target.files` is rejected.

### 3.9 `<video>` and `<audio>` (to `Video` / `AudioPlayer`, #1793)

`<video>` lowers onto the `Video` media component and `<audio>` onto `AudioPlayer`
([`media-components-v1.md`](../media-components-v1.md) section 3.2, [ADR-138](../../../decisions/ADR-138-media-engine.md)).
`src` and `<source src type>` children fill the node's `sources` list in document order; a single
`src` is the shorthand for one source and conflicts with a `<source>` child
(`TESSERA_JSX_PROP_CONFLICT`).

| Attribute | Result |
|---|---|
| `src` | the shorthand for one `sources` entry: non-empty string literal |
| `<source src type>` children | one `sources` entry each, in order; `src` is required, other attributes are `TESSERA_JSX_SUBSET_HTML_ATTR` |
| `poster`, `controls`, `loop`, `muted`, `preload` | the prop of the same name (`preload` is `none`, `metadata` or `auto`; another value is `TESSERA_JSX_SUBSET_HTML_ATTR`) |
| no `controls` | `controls={false}`: HTML draws no controls unless asked to |
| `defaultMuted` | uncontrolled `muted`; with `muted` on the same element it is `TESSERA_JSX_PROP_CONFLICT` |
| `currentTime` | `position` (seconds; a number literal, numeric string or expression) |
| `width`, `height` | becomes `style.width` / `style.height` like `img` (a number or numeric string is dp); with the same key in `style` it is `TESSERA_JSX_PROP_CONFLICT` |
| `autoplay`, `autoPlay` | `playing`; without `muted` or `defaultMuted` on the same element it is `TESSERA_JSX_MEDIA_AUTOPLAY_UNMUTED` (a screen never makes sound without user intent) |
| `playsInline`, `crossorigin`, `controlslist`, `disablePictureInPicture`, `disableRemotePlayback` | accepted and ignored, one `TESSERA_JSX_MEDIA_ATTR_IGNORED` warning per attribute |
| `<track>` children | deferred (media-components-v1 decision 3): one `TESSERA_JSX_MEDIA_TRACK_DEFERRED` warning each, no node |
| other children | `TESSERA_IR_UNSUPPORTED` |

A `<track>` child is the exception to `Video`/`AudioPlayer` declaring no children; the compiler
warns and drops it. The emitted `Video`/`AudioPlayer` node carries `media_sources` in the IR
(`video` / `audio` in the JSON writer), bounded to 16 entries (`TESSERA_IR_UNSUPPORTED`).

### 3.10 Table spans

`td`/`th` `colSpan` and `rowSpan` and `col`/`colgroup` `span` rename to `aria-colspan` and
`aria-rowspan` (`aria-colspan` for `span`). The value is a static integer literal or string; the layout
reads it from the node, clamps it to 1000, and a `rowSpan` of 0 reaches the end of the row group. Anything
else is `TESSERA_IR_UNSUPPORTED`. What the table engine does not do is in
[`table-layout.md`](../../design/table-layout.md) section 8.

## 4. DOM element types in `useRef`

In the type argument of `useRef` (subset 7), these names are accepted as the intrinsic on the right.
They are declared in the framework typings so that editors accept them; no import is needed in the
port, but writing one from `"tessera"` is also accepted.

| Name | Resolves to | Name | Resolves to |
|---|---|---|---|
| `HTMLDivElement`, `HTMLElement` | `View` | `HTMLButtonElement` | `Button` |
| `HTMLSpanElement`, `HTMLParagraphElement`, `HTMLHeadingElement`, `HTMLLabelElement`, `HTMLAnchorElement` | `Text` | `HTMLInputElement` | `TextInput` |
| `HTMLImageElement` | `Image` | `HTMLTextAreaElement` | `TextArea` |
| `HTMLUListElement`, `HTMLOListElement`, `HTMLLIElement` | `View` | | |

A ref has no `.current` in V1: `r.focus()` and `r.blur()` are the only members and are handler
statements (issue #226, [common-and-events.md](common-and-events.md) section 4). `r.current.focus()`
and every other member are rejected by subset section 9 ([Q6]).

## 5. Tags with no mapping

Every tag has one of the four statuses of [ADR-059](../../../decisions/ADR-059-html-tags-supported-not-rejected.md)
section 1. Section 2 lists the `mapped` tags and the `partial` (approximated) ones; this section lists the
rest, each tag `planned` with the issue that implements it or `rejected` with its reason. All of them are
`TESSERA_JSX_SUBSET_HTML_TAG`; the message names the issue or the reason and the suggestion is the Alternative.
The table is checked against the schema rows (`schema_alias_status`): a planned tag has a real issue, a
rejected tag has none, and the two lists agree.

| Tags | Status | Issue | Alternative |
|---|---|---|---|
| `optgroup`, `datalist` | planned | #1132 | `select` with flat `option`s is mapped (section 3.8); for groups or suggestions use the library `Selector` or `ComboBox` |
| `track` | planned | #1908 | `track` and captions come after V1; inside `<video>`/`<audio>` it is deferred with a warning (section 3.9), so draw captions as `Text` |
| `canvas` | rejected | - | Rejected for V1 (owner, 2026-12-30): there is no imperative drawing surface; use `CustomElement` ([`custom-elements-v1.md`](../custom-elements-v1.md)) |
| `popover` | rejected | - | There is no `<popover>` element: `popover` is a browser attribute; use the library `Popover` component over `<Overlay>` (issue #1210). The attribute family is rejected in section 3.1 |
| `title`, `style` | planned | #1209 | None: the app shell, `tessera.json` and `import "./file.css"` replace them. `title` waits for the window-title setting, `style` for the stylesheet engine |
| `noscript`, `template`, `slot` | rejected | - | There is no scripting-disabled state, no inert fragment and no shadow-DOM slot; a component or fragment is the reusable markup and `children` is the slot (ADR-059 section 1) |
| `iframe`, `embed`, `object`, `script` | rejected | - | They need a web engine or a JavaScript runtime (ADR-024, ADR-059 owner answer 5). Permanent; the `dangerouslySetInnerHTML` prop is on the same list and keeps its own `TESSERA_JSX_SUBSET_DOM` |

The twelve svg tags (`svg`, `g`, `circle`, `rect`, `line`, `polyline`, `polygon`, `ellipse`,
`path`, `defs`, `use`, `text`) are `mapped` rewrite rows of section 2: written inside an
`<svg viewBox>` they fold onto `Path` layer(s) or a positioned `Text` (section 5.1, #545/#1159), and
one outside an `<svg>` stays `TESSERA_JSX_SUBSET_HTML_TAG`. `picture` and `source` are `partial`
rows: `picture` is rewritten to its `img`, and `source` is only valid inside a `picture` (section
5.1, #1299); a `source` outside a `picture` is `TESSERA_JSX_SUBSET_HTML_TAG`, while inside a
`<video>` or `<audio>` it is a media source child (section 3.9).

A `partial` tag compiles with the warning `TESSERA_JSX_HTML_APPROX`, which names how it differs from
a browser (issue #1212). Today the only approximation is `<picture>` with its `<source>`s, reported
once per `<picture>`: it adds no node of its own, so only its `<img>` can be styled, and a
`<source type>` is judged at build time against the target's decoders. The texts are in
`include/tessera/compiler/html_approximations.hpp`. No setting turns the warning into an error.
Every front-end warning is reported by `tessera_codegen` and the `diagnostics` document, and stops
neither.

### 5.1 `svg` and `picture` rewrite (ADR-059 group F, #545)

A front-end pass runs before the rules, so the IR never sees an `svg` (it is a source rewrite like the shims, [react-compat.md](react-compat.md) section 4). An `<svg viewBox="0 0 24 24">` becomes one `Path`, or a `View` holding one `Path` per paint run plus one positioned `Text` per `<text>`:

- Shapes: `path` (`d`), `rect` (`x`, `y`, `width`, `height`, `rx`, `ry`), `circle`, `ellipse`, `line`, `polyline`, `polygon` (`points`), and `g` for grouping. Every geometry value is a plain number literal (no unit, no percent); each shape becomes path data (a circle is two arcs) and the shapes are joined into one `d`.
- Paint: `fill`, `stroke`, `strokeWidth`, `strokeLinecap`, `strokeLinejoin`, `fillRule`, `strokeDasharray`, `strokeDashoffset` are read from the `svg`, each `g` and each shape, the nearest winning, and must be literals (`currentColor` is kept, and `fill`/`stroke` take a `var()` as on a `Path`). The two dash attributes may also be expressions, as on a `Path`, on a shape (which then is a `Path` of its own) or on an `svg` that becomes one `Path`; on a `g`, or on an `svg` of several `Path`s, that is an error. A `path`, `rect`, `line`, `polyline` or `polygon` takes a literal `pathLength`, and it too is a `Path` of its own. A shape may carry a string-literal `className`: it starts its own paint run and the class goes on that run's `Path` (joined with the `svg`'s when the `svg` is that `Path`). With no `fill` anywhere the fill is `#000000`, as in SVG. A `Path` has one paint, so consecutive shapes of one paint share a `Path` and a change of paint starts the next layer: an `svg` of several paints becomes a `View` holding one `Path` per paint run in source order (each `position: absolute` over the whole view, sharing the `viewBox`). That `View` is `position: relative` (so its absolute layers fill the icon, not the viewport) and has no intrinsic size, so it needs `width`/`height`, a `style` object literal or a `className`; otherwise `TESSERA_JSX_SUBSET_SVG` (#1159).
- Paint servers and gradients (`#1159`): `fill`/`stroke` may also be `url(#id)` naming a `<linearGradient>` or `<radialGradient>` declared directly in `<defs>` (literal unique `id`; at most 64 gradients and 32 stops per gradient). Both accept `gradientUnits` (`objectBoundingBox` default or `userSpaceOnUse`), `spreadMethod` (`pad` default, `reflect`, `repeat`), `gradientTransform` (the same transform list, kept on the gradient), and plain-number coordinates: `x1`/`y1`/`x2`/`y2` (defaults 0,0,1,0 in `objectBoundingBox`, `userSpaceOnUse` requires `x2`) or `cx`/`cy`/`r`/`fx`/`fy`/`fr` (defaults 0.5,0.5,0.5,0.5,0.5,0 in `objectBoundingBox`; `userSpaceOnUse` requires `cx`/`cy`/`r`; focal defaults to the centre, `fr` to 0). `<stop>` children take `offset` (plain or `%`, 0..1, non-decreasing), `stopColor` (`#rgb`/`#rrggbb`) and `stopOpacity` (0..1). A gradient is indexed before drawing, and `href`/`xlinkHref` (`#id`, same kind only, no cycles, at most 16 levels) inherits absent attributes and stops. The rewrite resolves each reference into a canonical descriptor on the `Path` (`fillGradient`/`strokeGradient`, `include/tessera/compiler/svg_gradient.hpp`); codegen writes the matching gradient into the synthesized document's `<defs>` and `url(#id)` paints ([`elements-other.md`](elements-other.md) section 1). Percent coordinates, non-hex stops, external or fallback `url()`, unknown attributes/children, duplicate or missing ids, cycles and the caps are `TESSERA_JSX_SUBSET_SVG`.
- Opacity (`opacity`, `fillOpacity`, `strokeOpacity`, #1159): read like paint from the `svg`, each `g` and each shape (nearest wins), must be plain numbers 0..1 (clamped), and ride the paint map into the `Path` as number props; codegen writes them into the synthesized document after `stroke-width`.
- Transform (`transform`, #1159): a list of `translate`/`scale`/`rotate`/`skewX`/`skewY`/`matrix` on the `svg`, a `g` or a shape composes (outer first) and is baked into the path data at rewrite time - absolute commands stay absolute, arcs keep their radii only under a rotation/reflection-free uniform scale and are otherwise traced as cubics. A malformed list or unparseable path data is `TESSERA_JSX_SUBSET_SVG` naming the attribute.
- `viewBox` is required and literal. `width`/`height` (plain numbers) become `style={{ width, height }}`; with an explicit `style` they are an error. `className`, `style`, `id`, `key` and `aria-*` go to the `Path` (or to the `View` of several paints); `xmlns`, `version`, `focusable` are dropped.
- `defs`/`use` (`#1159`): `<defs>` holds shapes, groups, `<use>` and gradients; it draws nothing itself and every
  `id` on a shape, group or `<use>` inside it is indexed before drawing starts, so a `<use href="#id">`
  may reference a definition written later. `<use>` (`href` or `xlinkHref`, literal `#id`; optional
  `x`/`y` plain numbers) expands the definition in place with the use's paint, opacity and transform
  inherited by the definition (nearest wins, as for `<g>`); `transform` composes outer first and the
  `x`/`y` translation is appended inside it, then everything is baked into the path data. A missing
  `#id`, a duplicate id, a non-literal reference, a self/mutual reference cycle, a use chain deeper
  than 32 or an expansion over 4,096 shapes is `TESSERA_JSX_SUBSET_SVG` (ADR-127 caps).
- `<text>` (`#1159`) is a conservative mapping to a host `Text` layer. It needs literal positive `width` and `height` on the `<svg>` so the default `preserveAspectRatio="xMidYMid meet"` viewport can map viewBox coordinates and font size to the pixel box; a missing or non-literal size is a named error. Supported attributes (inherited from the `<svg>`/`<g>` paint where applicable): `x`, `y` (plain numbers, default 0), `fontSize` (positive plain number, default 16), `fontFamily` (literal string), `fontWeight` (number or `normal`/`bold`, mapped to 400/700; relative `bolder`/`lighter` are rejected), `fill` (solid colour or `currentColor`, default `#000000`), `opacity`, `fillOpacity`, `textAnchor="start"` only, and `dominantBaseline` `auto`/`alphabetic` only. The literal text becomes a `Text` child (a `View` wraps it, as for mixed layers) with `position: absolute`, scaled `left`/`top`/`fontSize`, `color` (omitted for `currentColor`, so the inherited host colour applies), `whiteSpace: nowrap`, `baselineOffset={0}` (paint puts the alphabetic baseline at SVG's `y`), and font/opacity style. `<tspan>`, dynamic children, transforms on or above the text, non-`start` anchors, other baselines, strokes, gradient or `none` fills, percentages and unsupported attributes are `TESSERA_JSX_SUBSET_SVG` errors naming the feature.
- Dynamic children: `{list.map(x => <path key={...} />)}` and `{cond && <path />}` (also a ternary whose arms are shapes or `null`), at any depth of `g`. The element is one shape and becomes a `Path` layer of its own in the `View` (so the `svg` needs a size, as for several paints), filling it and sharing the `viewBox`, in source order; the list and conditional rules of the subset apply unchanged (expression body, `key` on the element). It inherits the paint and `transform` of the `svg` and `g`. On it, `d` of a `path` and `cx`/`cy` of a `circle` may be expressions (a computed shape takes no `transform`; a computed `d` takes no arc command, which the runtime path parser does not carry; `r` is a literal), as may `className`, `key`, `id`, `strokeDasharray` and `strokeDashoffset`; `pathLength` and the other paint and geometry are literals. Each item is a full-box vector layer, so the cost grows with the list.
- Not supported, each `TESSERA_JSX_SUBSET_SVG` naming the feature: `clipPath`/`mask`/`filter`, nested `svg`, spreads, dynamic children other than the ones below, and the gradient and text forms outside the subsets above.
- `<picture>` holds `<source>` elements and one `<img>`, and is rewritten to that `<img>`; its only own supported attribute is `key`, which moves onto the `<img>`. A `<source>` accepts `srcSet`, `sizes`, `media`, `type` and `key`; any other attribute or a spread is `TESSERA_JSX_SUBSET_SVG`. One media-less `<source srcSet sizes>` over an `<img src>` fallback is the flat `srcSet` form the `Image` already carries: the source's `srcSet` and `sizes` are copied onto the `<img>` (an explicit `srcSet`/`sizes` on the `<img>` wins), and no `TESSERA_JSX_PICTURE_SOURCE` warning is reported. Every other shape — a source `media` condition or `type`, or several sources, which need one priority group each — becomes the structured `Image sources={[...]}` prop (ADR-092, [#1299](https://github.com/thnak/Tessera/issues/1299)): one group per `<source>` in source order `{ media?, sizes?, type?, candidates: [{ src, x?, w? }] }`, then the `<img>` fallback as the last group (its `src` and `srcSet` are the fallback candidates, so a window that matches no `<source>` still paints the `<img>`); the runtime's grouped selection (`image_source.hpp`) picks the first group whose `media` matches. A `<source>` whose `srcSet` is dynamic or malformed keeps the `<img>` and reports `TESSERA_JSX_PICTURE_SOURCE`. A `<source srcSet>` candidate may be an `https://` URL (a network source, #1300); one whose scheme V1 does not load (`http:`, `file:`, `data:`) is dropped with a `TESSERA_JSX_PICTURE_SOURCE` warning, the same rule codegen applies to a `src`. A `<source type="...">` the active target cannot decode (the build-time decode-capability table per platform: V1 `windows` and `linux` decode `image/png`, `image/jpeg` and `image/webp`, ignoring `;` parameters and case) is dropped at build time with a `TESSERA_JSX_PICTURE_SOURCE` warning naming the source and the target (decision 2 of #1299, #1359); the target is `--target` of `tessera_codegen`, defaulting to the host platform. The remaining sources and the `<img>` lower as usual; a `<picture>` left with no source for the target (every `<source>` dropped and the `<img>` naming no fallback) is a `TESSERA_JSX_PICTURE_SOURCE` error. (The svg rewrite above covers shapes, gradients, `<text>`, `transform`, opacity and `defs`/`use`, #1159.)

Owner decision (2026-12-30): `canvas` is rejected for V1, `track` and captions come after V1
([#1908](https://github.com/thnak/Tessera/issues/1908)), and `video` and `audio` lower onto the media
components (section 3.9, ADR-138).

## 6. Diagnostics

| Code | When | Severity |
|---|---|---|
| `TESSERA_JSX_SUBSET_HTML_TAG` | A lowercase tag with no mapping (section 5 or unknown). The code is kept for this case only | error |
| `TESSERA_JSX_HTML_APPROX` | A `partial` tag was compiled (section 5): one per `<picture>`, naming the deviation | warning |
| `TESSERA_JSX_HTML_DOCUMENT_TAG` | `html`, `head`, `body`, `meta`, `link` or `base` written in a component (section 2.1). The tag has no effect; the node tree is unchanged and the children of `html`, `body` and `head` are spliced where it stood | warning |
| `TESSERA_JSX_SUBSET_HTML_ATTR` | An attribute with no V1 meaning on an alias or any intrinsic (new code) | error |
| `TESSERA_JSX_SUBSET_HTML_INPUT_TYPE` | `input type` outside section 3.2 (new code) | error |
| `TESSERA_JSX_PROP_CONFLICT` | `img width` with `style.width` and similar | error |
| `TESSERA_JSX_MEDIA_ATTR_IGNORED` | An ignored HTML media attribute on `<video>`/`<audio>` (section 3.9): one per attribute | warning |
| `TESSERA_JSX_MEDIA_TRACK_DEFERRED` | A `<track>` child on `<video>`/`<audio>` (section 3.9, media-components-v1 decision 3) | warning |
| `TESSERA_JSX_MEDIA_AUTOPLAY_UNMUTED` | `autoplay` on `<video>`/`<audio>` without `muted` or `defaultMuted` (section 3.9) | error |
| `TESSERA_JSX_SUBSET_SVG` | An SVG feature a `Path` cannot carry, or a shape that is not literal (section 5.1) | error |
| `TESSERA_JSX_RESERVED_CLASS` | An author `className` literal uses the reserved `tsr-` prefix (rule 10) | error |
| `TESSERA_JSX_PICTURE_SOURCE` | A `picture` `source` was dropped for the `img` fallback (section 5.1) | warning |

Both new codes carry a suggestion text with one text edit where the fix is mechanical (`class` to
`className`, `onMouseDown` to `onPointerDown`).
