# User-agent audit: every element against a browser

[ADR-063](../../decisions/ADR-063-browser-matching-user-agent-defaults.md) says an unstyled element looks like it does in a browser, and every difference is either fixed or a named exception. This page is the record of that audit (issue #606): how it is measured, what it found, what is fixed, and the exceptions with their reasons.

## Method

`scripts/ua_audit/run.mjs` renders one markup per element twice and compares the boxes:

- **Chromium** (Playwright): the element as HTML in a `display: flow-root` wrapper, so margins stay inside it and read as the element's offset. `line-height: 1.2` and the engine's test font are forced, because line height is a font metric, not a user-agent default.
- **Tessera**: the same markup as TSX through `tessera_scene_preview --scene-json`, with an author stylesheet that is empty, so the preview's fallback sheet does not apply and only the user-agent sheet is measured.

The cases are in `scripts/ua_audit/cases.json`. A row is `same` when the wrapper height (the space the element takes in flow) matches within 0.5px, and, for a block, the element's own box as well. For an inline-block control the control's own box is compared, since the line box's descender gap cannot exist in a flex column.

`scripts/ua_audit/states.mjs` measures the controls and links in Chromium per state (default, hover,
active, focus-visible, disabled): computed values plus the painted pixels across the left edge,
because the `auto` focus ring is not what its computed value says. The values the sheet copies are
pinned in `tests/unit/ua_stylesheet_tests.cpp`; Tessera's side is not pixel-compared per state.

```text
node scripts/ua_audit/run.mjs --chrome <chrome.exe> --preview build/ninja-msvc/src/compiler/codegen/tessera_scene_preview.exe
```

Playwright is not a repository dependency (set `NODE_PATH` to a directory that has it). This harness covers geometry, which is where most of the gaps were.

## Results

Box size at a 400px viewport, 16px root, before and after this change.

| Element | Chromium | Before | After |
|---|---|---|---|
| `div`, `section`, `nav` (View) | block, full width | flex **row**: children side by side, shrunk to 32px | same |
| `h1` | 32px bold, margin 21.44px | 16px, no margin | same |
| `h2` ... `h6` | 24, 18.72, 16, 13.28, 10.72px; margins 19.92 ... 24.98px | 16px, no margin | same |
| `ul`, `ol`, `menu` | margin 16px, padding-left 40px | no margin, no indent | same (marker: exception) |
| `a` | blue, underlined | plain text | colour and underline |
| `input` | 176 x 22, 1px border, 13.33px font | **0 x 0** | same |
| `textarea` | 161 x 38 | **0 x 0** | same |
| `button` | height 22, 13.33px font, grey face | 25px, no face | same height, face and hover/active |
| `p` | margin 16px 0 | no margin | same (`role="paragraph"`) |
| `figure` | margin 16px 40px | no margin | same |
| list inside a list (two items) | 38px high | 70px | same |
| `pre` | 13px font, 15.6px high | 16px font, 19.2px | same (`code`, `kbd`: same font size) |
| `textarea rows={5}` | 86px high | 38px in the preview | same |
| `input type="password"` | a masked field | rejected: `type` unknown | same (`secure`) |
| `img width height` | 100 x 50 | rejected: `width` unknown | same |

The state measurements (Chromium 1255, DPR 1):

| Element, state | Chromium | Before | After |
|---|---|---|---|
| `button:active` border | `#8d8d8d` | `#767676` | same |
| `input`, `textarea` hover border | `#4f4f4f` | `#767676` | same |
| Focus ring on a control | 2px `#101010` over the border and inside | `box-shadow` outside it | `outline` with `outline-offset: -2px` |
| Focus ring on a link or a `tabIndex` box | 2px `#101010` outside | none | `outline` |
| Cursor on a field / a link / a disabled field | text / pointer / default | arrow | same |
| `a[href]:active` | `#ff0000` | `#0000ee` | same |
| `a` without `href` | plain text | blue, underlined | plain |
| Placeholder | `#757575` | `#808080` (half alpha) | `#757575`, on every text colour (measured in Chromium 159: a blue field's placeholder is grey too) |

"Before" for a project that has any author CSS: the preview's fallback sheet hid most of these for a project with none.

## Fixed

- `View { display: block; }`: a `div` is block, not a flex row.
- `Scroll { display: block; overflow: auto; }`: the scroll container is an `overflow: auto` div. Its children stack, and it has `min-height: auto` of zero as a flex item (V-32).
- `figure` has Chrome's `margin: 1em 40px`; a list inside a list has no vertical margin; `code`, `kbd` and `pre` are 13px (0.8125em), Chrome's size for `font-family: monospace`.
- Links are `a[aria-href]`: an `a` without `href`, and a hand-written `role="link"`, are plain text as in a browser. The pointer cursor and the red active colour go with them.
- `:focus-visible` draws the ring on every focused element as a real `outline`, so an author `outline: none` or their own outline replaces it (the component library's rings no longer paint over a second UA ring).
- The HTML rewrites the alias table declared but lowering lacked: `input type` (`secure`, `inputMode`, a named error for other types) and `img width`/`height`. `textarea rows` is sized per line in the preview as in generated code.
- `h1`-`h6`: bold, size and margin per level. The level reaches the style engine as `aria-level`, which the alias now injects ([`html-aliases.md`](../specs/jsx-intrinsics-v1/html-aliases.md)), and the style tree exposes `role` and `aria-*` as attributes, so `[role="list"]` and `[aria-level="2"]` select as in a browser.
- `p`: the alias injects `role="paragraph"` (a new role token, a11y role and AT-SPI/UIA mapping), so `p` is told apart from `span` and gets the 16px margin.
- `ul`/`ol` margin and indent, links with an `href` blue and underlined; list markers (`disc`/`circle`/`square` by depth, `decimal` for `ol`) drawn by the items (issue #541). The indent is scoped to the alias tag `ul`/`ol`, not to `role="list"`: a hand-written `<View role="list">` or a `VirtualList`/`VirtualGrid` root (which also carries the role) keeps no list indent or margin (issue #1252). `<menu>` (#1210) is the browser's inline list of commands: Chrome styles it exactly like `ul`, so it shares the margin, indent and `disc` marker through its alias tag; its `role="menu"` alone (a hand-written popup) keeps no indent, as with `ul`.
- Canvas background: the window root has no background of its own, so the app root view's opaque `background-color` is laid over the whole window first (`PaintContext::canvas`, `canvas_background`), as a browser propagates the root/`body` background to the canvas. The view keeps its laid-out box; a translucent colour is not propagated (it would blend twice), and the root's own background wins. The host latches a full redraw when the colour changes.
- `pre`, `blockquote`, `hr` (issue #541): `pre` is a block with a 1em vertical margin (its monospace face and `white-space: pre` are the alias's own defaults), `blockquote` has `margin: 1em 40px`, and `hr` is a zero-height box with a 1px dark top and light bottom edge (Chrome's `inset` rule) and a 0.5em margin. They select by the tag the alias keeps, as they have no role.
- `Button`, `TextInput`, `TextArea`: a size, a 1px border, radius 2px, the 13.33px control font, black on a light face, and the Chrome hover and active colours for `Button`. `Button` shrinks to its own width in a block parent (inline-block) but stretches as a flex item of a flex container, as in Chrome: its `align-self` is a marker the layout resolves per parent (issue #1018). `TextInput`/`TextArea` use `min-width`/`min-height` (border-box 176x22, 161x38, written content-box: 168x16, 153x32; the fields are content-box as in Chrome, issue #973) and stay stretchable, so a field in a flex column fills it as in a browser; the one difference is that a bare input in a block parent fills the row instead of 176px (a named exception below).

- States: `Button:disabled`, `TextInput:disabled`, `TextArea:disabled` fade to Chrome's 30% face, border and text (after hover/active, so a disabled control does not react); `Button` has the hover and active colours and the fields the hover border.

- `::placeholder` matches: its `color` and `opacity` paint an empty field's placeholder. Every field gets Chrome's `#757575`, whatever its text colour and also when disabled; the engine used to fade the text colour instead.

## Open (not fixed, with a reason)

| Gap | Why it is open |
|---|---|
| Text selection highlight | Headless Chromium paints the inactive highlight, so the focused default was not measured. |
| `input autoComplete`, `textarea wrap="soft"/"off"` | Declared rewrites that lowering does not apply yet; they do not change the look. |
| `select` | Not mapped yet (#1132). |
| Tessera's per-state pixels | Only Chromium's side is measured per state; the engine's values are pinned by unit tests. |

## Exceptions (impossible or deliberately different)

| Difference | Reason |
|---|---|
| Adjacent block margins do not collapse | Layout is a flex column per container; margin collapsing is a block-formatting-context rule with no equivalent. Two stacked headings sit further apart than in a browser. |
| Markers are on the left; `::marker` and `counter()` were not modelled | `inside` flows the marker into the first line of the item's first Text ([`list-style-inside.md`](../design/list-style-inside.md)); `list-style-image` draws a 1 em square ([`list-style-image.md`](../design/list-style-image.md)); `::marker`, the counter longhands, `content: counter()`/`counters()` and `display: list-item` are in [`counters.md`](../design/counters.md); the rest is in [`list-style.md`](../design/list-style.md). |
| No inline boxes: `span`, `a`, `strong`, `em`, `code` are blocks | Text flows as one block per element, so two adjacent inline elements stack. Inline formatting is a separate feature. |
| `code`, `kbd`, `pre` and `textarea` are not monospace | The default app font stack has one face; a monospace face is a font-bundling decision. |
| `small`, `sub`, `sup`, `code`, `kbd` outside `Text` take their own smaller line | No inline boxes: in a browser the parent's line stays 16px high. |
| An `img` in a block has no line-box descender gap | Same inline-box limit: the image's own box matches. |
| A block's first child margin does not collapse through its parent | Margin collapsing, as above. |
| Visited links are not purple | There is no browsing history. |
| Two inline-block controls side by side stack | Same inline-flow limit: a column cannot place them on one line. |
| The window root has no 8px margin | Deliberate, owner decided on 2026-12-23 (issue #606, [ADR-063](../../decisions/ADR-063-browser-matching-user-agent-defaults.md#owner-decided-exceptions)): an app window is not a document page, so the root fills it edge to edge. |
| Colour scheme | The UA colours are Chrome's light-scheme values (black on light, link `#0000ee`); a dark scheme needs `color-scheme` support. |
| A bare `input`/`textarea` in a block parent fills the row | A browser sizes an inline-block input to 176px; here a block is a stretching column, and a fixed width would stop fields stretching in flex layouts (the gallery's form). The audit ignores `width` for these two. |
| Text width of controls | The width of a button follows the text measurer; the harness uses the test font, so widths differ by font and are not compared. |

## Page parity (the showcase sample)

`scripts/ua_audit/page.mjs` compares a whole sample with its browser twin (`tools/parity/showcase.html`, no reset, the sample's own stylesheets) element by element at two widths. First run on `samples/showcase` found:

| Finding | Status |
|---|---|
| Controls inherited `line-height` (button 42.5px instead of 40px) | fixed: `Button, TextInput, TextArea { line-height: normal }` |
| Author `h1 { ... }`, `h3 { ... }`, `a { ... }` never match: the tag is not kept | fixed (#610): an alias keeps its tag as `tag`, which a type selector matches |
| `max-width` + `margin: 0 auto` on the page root: 866px off-centre at 900, 426px at 400 | fixed (#611): a block child with `width: auto` and auto margins fills up to `max-width` and centres, root included |
| A page taller than the window was squeezed to the window height (a 751px page at 300px: hero 79px instead of 260px) | fixed (#611): a child of `display: block` never shrinks, so content overflows the window and is cut at its edge, as in a browser viewport (scrolling is separate) |
| Root is the window height: taller content shrinks instead of growing | fixed (#611): the root is at least the viewport tall and grows with its content. The area no author paints is the canvas colour, white as a browser's default canvas (it was a navy app background, which showed as a dark strip under a short page); a background on the root paints the whole window. Dark colour scheme still has a white canvas by default: named exception (colour scheme) |
| 8px collapsed margin between `h1` and the next paragraph shows as 16px | named exception (margin collapsing, above) |
| Text width and wrapping | the harness uses the stub measurer, so a wrapped text node differs by line count; reported as `text`, not counted |

### The Studio samples (issue #1018)

Run on the Linux box against Chromium, 900x700 and 400x800, with the twins' body pinned to the stub's
line height of 1.2 (a font metric, not a user-agent default). Demo, Counter and Lists match; Grid
matches apart from text widths; Motion differs only in text-driven widths. Found and fixed:

| Finding | Status |
|---|---|
| A `Button` in a flex column kept the UA `align-self: flex-start` (56px wide where Chrome stretches it to 360px) | fixed: the sheet writes a marker the layout turns into `flex-start` only for a child of `display: block` |
| A grid item with `container-type: inline-size` was 0 wide (the zero written for containment pinned it) | fixed: a grid item is stretched to its area when placed; it still contributes zero to track sizing |
| `1fr` tracks were never narrower than their items' unwrapped text (a card row overflowed, the header was 416px at 400px) | fixed: a container item's min-content is the reach of its descendants laid out at zero width |
| An auto grid row was sized for the unwrapped text, so a wrapped card overflowed its row | fixed: heights are measured again at the resolved column width |
| `@container` never matched in the preview (the layout input used the plain style pass, which takes no container source) or in a one-shot `--scene-json` | fixed: the preview pass is memoised against the settle loop's source, and a one-shot render settles once |

Named exceptions (not counted by the harness): text width and wrapping come from the stub measurer
(a link or heading is a few pixels narrower or wider than Chromium's real face; the Motion drawer, sized by its
paragraph, follows), and the Button/TextInput caption sits in a child the harness skips.

## Adding a rule

Find the difference with the harness, add the rule to `ua_stylesheet_text()` with a comment naming the browser behaviour, pin it in `tests/unit/ua_stylesheet_tests.cpp`, and move the row from Open to Fixed here. A difference with no rule and no row above is a bug.
