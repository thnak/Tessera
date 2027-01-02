# Stylesheet v1 specification

Status: **proposed** (Big Step B2, the runtime slice; see [`AGENTS.md`](../../AGENTS.md#big-steps-group-work-dont-micro-step)).
Normative for `ui/style`. The CSS tokenizer (offsets, comments, escapes, strings, numbers,
dimensions, percentages, functions, at-keywords, hashes, match tokens, Unicode ranges) is
implemented in `src/ui/style/syntax/tokenizer.cpp`, and the tolerant rule/declaration/at-rule parser in
`src/ui/style/syntax/parser.cpp`; selector parsing/specificity is implemented in
`src/ui/style/selector/selector.cpp`, with right-to-left matching and id/class/tag indexing in
`src/ui/style/selector/selector_match.cpp`, and the origin/importance/specificity/source-order cascade plus
inheritance/computed-style model in `src/ui/style/properties/cascade.cpp`; the top-level pipeline
(parse -> selector index -> cascade -> computed style) is in `src/ui/style/stylesheet/compiled_stylesheet.cpp`.
The property registry (supported properties, initial values, box/pair/flex shorthand expansion,
and diagnostics) is `src/ui/style/properties/property_registry.cpp`; CSS color parsing/SRGB interpolation is
`src/ui/style/color/color.cpp` (named/hex/rgb/rgba/hsl/hsla). At-rule application for `@media`
(width/height/resolution/orientation/color-scheme/reduced-motion/aspect-ratio/hover/pointer/
device-posture/viewport-segments, `min-`/`max-` and the range form) is in `media_query.cpp`, `keyframes.cpp`, `supports.cpp` and
`compiled_stylesheet.cpp`. `@supports` evaluates registry-level declarations with `not`/`and`/`or`.
Decision: [ADR-016](../../decisions/ADR-016-stylesheet-engine.md) (stylesheet engine).

Terms: **V1** is the first release scope ([`AGENTS.md`](../../AGENTS.md#non-negotiables), item 8);
**V1.1** is the release after V1 (this file names it only for `@property` and `revert*`);
**Later** means planned after V1 with no release specified. **ComputedStyle** is the typed style
after cascade and inheritance. **StyleNode** is the minimal node view the selector matcher sees.
the layout engine is the native formatting-context layer ([ADR-143](../../decisions/ADR-143-layout-formatting-contexts.md)).
**Batched 2D** is the quad/SDF (signed distance field) renderer. **Golden** is a deterministic
reference image. **UA** is user-agent. Other project terms: [glossary](../reference/glossary.md).

## 1. Scope

Tessera supports a **full CSS engine architecture** with two deliberately separate layers:

1. **Syntax** — parse modern CSS (CSS3/4-era syntax) without a browser or DOM.
2. **Semantics** — compute a typed style for a scene-graph node according to the
   compatibility matrix in §11.

"Full CSS engine" here means **full syntax + a documented semantic matrix**, not a claim that
every CSS module is implemented in V1. Unsupported properties and at-rules must still parse,
produce diagnostics, and degrade gracefully. A literal implementation of every CSS module is
unbounded and conflicts with the deterministic V1 goal.

The engine is used by both the build-time compiler and the production runtime. It never depends
on a browser, a DOM, JavaScript, or the platform text stack.

## 2. Goals

- Parse real `.css` files, inline style strings, and inline `style="..."` attributes.
- Match selectors against a minimal `StyleNode` (tag, id, classes, attributes, pseudo-states).
- Implement the CSS cascade, specificity, inheritance, custom properties, and `!important`.
- Produce a typed `ComputedStyle` consumed by layout (the formatting contexts), paint (batched 2D), and animation.
- Be deterministic: stable rule order, fixed viewport/DPI, no wall clock, no system fonts.
- Be fast enough for 10k+ nodes: indexed selectors, cached computed styles, dirty invalidation.
- Preserve unknown syntax for forward compatibility; never crash on invalid CSS.

## 3. Non-goals (V1)

- HTML parsing, DOM, browser layout, or JavaScript.
- Full CSS Grid (subgrid and features the compatibility matrix does not list); grid lanes (`display: grid-lanes`) is its own formatting context ([`grid-lanes-v1.md`](grid-lanes-v1.md)).
- Full SVG/CSS path/filter/shader effects.
- Every color space and every `@`-rule.
- CSS nesting in V1 (skipped with a diagnostic; the release that evaluates it is not specified, see
  section 17). Isolation is by class scoping ([`css-isolation.md`](../design/css-isolation.md)).
- Web fonts beyond committed test fonts ([ADR-006](../../decisions/ADR-006-text-stack.md), text stack).
- Browser-style quirks modes, vendor prefixes semantics, or importing a browser's UA stylesheet wholesale. The user-agent origin reproduces the browser's default look rule by rule, as far as possible, and names each impossible exception ([ADR-063](../../decisions/ADR-063-browser-matching-user-agent-defaults.md)).

## 4. Pipeline

```text
source(.css / inline)
  -> tokenizer
  -> parser -> StyleSheet AST
  -> property registry: validate + expand shorthands
  -> selector index (id / class / tag)
  -> match per node -> declarations
  -> cascade (origin, importance, specificity, order)
  -> inheritance + custom properties
  -> ComputedStyle (layout + paint + animation)
  -> dirty flags -> layout / paint / animation
```

Build-time and runtime use the same engine. Build-time may serialize the AST or a precomputed
rule table; runtime must produce identical results for the same inputs.

## 5. Syntax

### 5.1 Tokenizer

Must handle:

- whitespace, comments (`/* ... */`), CDO/CDC (`<!--`, `-->`)
- identifiers, escapes (`\26`, `\0000E9`)
- strings (single and double quoted, escapes, line continuations)
- numbers, integers, percentages, dimensions (`12px`, `1.5em`, `50%`)
- hash tokens (`#fff`, `#id`)
- functions (`rgb(...)`, `var(...)`, `calc(...)`, `url(...)`)
- delimiters and combinators
- Unicode ranges and `@`-keywords
- source offsets for diagnostics

### 5.2 Structure

```css
@import "tokens.css";
@layer base, components;

@media (min-width: 900px) and (prefers-color-scheme: dark) {
  .card:hover > .title {
    color: var(--text-strong);
    padding: 8px 12px;
  }
}

@keyframes pulse {
  from { opacity: 1; }
  to   { opacity: 0.5; }
}

.card {
  display: flex;
  flex-direction: column;
  gap: 8px;
  border-radius: 12px;
  transition: opacity 120ms ease-out;
}
```

### 5.3 Declarations

- `property: value;`
- `property: value !important;`
- custom properties: `--name: value;`
- empty declarations are ignored
- unknown properties (not recognized as CSS at all) are preserved in the AST and reported by the parser once per `(property, source)` pair; this is a different event from the per-`(rule, property)` "unsupported declaration" diagnostic in section 11

## 6. Selectors

### 6.1 Supported selector grammar

- type: `button`, `*`
- class: `.card`; the `tsr-` prefix is reserved for the `.tsr-<tag>` class the compiler adds to a node resolved from a lowercase HTML tag ([`html-aliases.md`](jsx-intrinsics-v1/html-aliases.md) rule 10), so an author class never uses it and a CSS module leaves `.tsr-*` unscoped
- id: `#main`
- attribute: `[disabled]`, `[data-role="tab"]`, `[lang|=en]`, `[class~="x"]`,
  `[href^="https"]`, `[href$=".pdf"]`, `[title*="hello"]`
- combinators: descendant (` `), child (`>`), adjacent sibling (`+`), general sibling (`~`)
- pseudo-classes:
  - state: `:hover`, `:active`, `:focus`, `:focus-visible`, `:focus-within`, `:disabled`, `:checked`,
    `:enabled`, `:required`, `:optional`, `:visited` (no history in V1; always false)
  - structural: `:first-child`, `:last-child`, `:only-child`, `:nth-child(An+B)`,
    `:nth-last-child(An+B)`, `:first-of-type`, `:last-of-type`, `:empty`, `:root`
  - logical: `:not(...)`, `:is(...)`, `:where(...)`
  - `:has(<relative selector list>)` is matched (issue #622) against the node's descendants and
    following siblings at its most specific argument's specificity; `@supports selector(:has(a))` is true
- pseudo-elements: `::selection` is implemented (issue #1306): its `background-color` fills a text selection (none declared keeps the default, the text color at 0.35 alpha) and its `color` recolours the selected glyphs (none declared keeps the element color; `currentColor` is the element color; `transparent` hides them). `::marker` is implemented for outside list markers (issue #1005): its `color`, font properties and `content` style the marker, and `content` resolves quoted strings and `counter()`/`counters()` over the CSS counter longhands ([`counters.md`](../design/counters.md)). `::placeholder` styles an empty field's placeholder: its `color` and `opacity` apply (the user-agent sheet declares Chrome's `#757575`); `::before` and `::after` are parsed but never match and paint nothing (generated boxes are out of V1), so `@supports selector()` is false for them; component parts `::part(<ident>+)` are implemented ([`component-parts-v1.md`](component-parts-v1.md))
- `:not()`/`:is()`/`:where()` accept a selector list; `:where()` contributes zero specificity

### 6.2 Matching rules

- Matching is right-to-left for performance.
- A selector list is a disjunction; each complex selector has its own specificity.
- `:root` matches the scene root.
- `:hover`/`:active`/`:focus` are driven by the input pseudo-state dispatcher (section 12, Input). `:focus-within` matches the focused node and every ancestor of it; the focus manager sets and clears the bit on exactly the nodes whose answer changed, so a focus move restyles only the branch below the common ancestor. `@supports selector(:focus-within)` is true.
- Sibling combinators use the scene-graph child order (paint order).
- No shadow DOM and no slot tree in V1. `::part(<ident>+)` crosses a component boundary ([`component-parts-v1.md`](component-parts-v1.md), ADR-047 item 3); an isolation boundary (ADR-141 section 3) stops global rules from matching inside it and enables `:host`, `:host(<compound-selector>)` and `::slotted(<compound-selector>)` on its root and marked app-provided content.
## 7. Cascade

### 7.1 Origins

Lowest to highest:

1. user-agent (Tessera's small built-in defaults, `ui::style::ua_stylesheet_text()`: each rule mirrors a browser's behavior for that element, ADR-063; the audited elements, the open gaps and the named exceptions are in [`ua-audit.md`](../reference/ua-audit.md)). One further user-agent declaration is not a rule: a component host defaults to `display: contents` (ADR-136), so a callee root's flex sizing reaches the caller's parent; a `flex-grow`/`flex-shrink` the host's computed style itself declares travels to that root when the root declares none (ADR-136 decision 6), and so do the host's declared margins, edge for edge (decision 7); an author declaration on the host name wins it a real box back; a root that observes its own size is unaffected, because the observation reads the root's own box
2. user
3. author
4. inline `style="..."`
5. animations (not implemented in the first cascade slice; no release specified)
6. `!important` reverses origin precedence per CSS (important: user-agent > user > author; the
   list above is the order for normal declarations)

### 7.2 Ordering key

For each declaration:

```text
(origin, importance, specificity, source_order)
```

- `!important` wins over normal declarations; among important declarations the origin order
  is reversed per CSS Cascade: user-agent > user > author, and within the author origin an
  inline `style="..."` declaration beats author rules.
- Specificity is `(ids, classes/attributes/pseudo-classes, types/pseudo-elements)`; `::part()` counts as a pseudo-element and its names add nothing.
- `:where()` contributes zero specificity.
- Equal keys are resolved by source order; the later declaration wins.
- Build-time and runtime must use the same stable source ordering.

Sheets from several files enter one cascade in **import-graph order**: depth-first from the app
root, imports visited in source order, each file placed at its first occurrence (post-order). The
sheet order is the high part of `source_order` and the declaration order inside a file is the low
part, so a later sheet wins an otherwise equal key. Every first-party library sheet is written inside
`@layer tessera-ui`, so unlayered app CSS beats it however it is loaded and whatever its specificity
([`css-isolation.md`](../design/css-isolation.md#names-shared-with-tessera-ui)); the combination
algorithm, layer remapping and the `AppHost` registration API are specified in
[`compiled-stylesheet-v1.md`](compiled-stylesheet-v1.md) section 10.

### 7.3 Inheritance

- Inherited by default: `color`, `font-*`, `line-height`, `letter-spacing`, `word-spacing`, `text-align`,
  `text-transform`, `white-space`, `visibility`, `cursor`, `direction`, `writing-mode`, `text-decoration-*`,
  `text-indent`, `text-wrap`, `overflow-wrap`, `word-break`, `hyphens` (modeled as inheritance), `fill`, `stroke`, `stroke-width`, `stroke-linecap`, `stroke-dasharray`, `stroke-dashoffset` (SVG paint on `Path`, empty/`none`/`0` initial); `d` is **not** inherited (a presentation attribute on the element).
- Non-inherited properties reset to their initial value unless matched.
- `inherit`, `initial`, `unset`, `revert`, `revert-layer` are parsed (`revert*` is a V1.1 semantic,
  treated as `unset` with a diagnostic); `all` applies one of them to every longhand but `direction`.
- The root inherits from the UA defaults.

### 7.4 Shorthands

The property registry expands shorthands into longhands before the cascade:

- `margin`, `padding`, `border`, `border-top/right/bottom/left`, `border-radius`, `border-width/style/color`, `font` (system-font, `small-caps` and stretch forms are diagnosed)
- `flex`, `gap`, `overflow`, `inset` (top/right/bottom/left), `place-items`, `place-content`
- logical: `margin-inline`, `padding-inline`, `inset-inline`, `inset-block`, `margin-block`, `padding-block`, `border-inline-width/style/color`,
  `border-inline-start`, `border-inline-end` (section 11.1)
- `transition`/`animation` are registered for the cascade and `@supports` only; the animation
  module parses them (section 11). `background` expands to `background-color`, the
  `background-image` layer list and its `-position`/`-size`/`-repeat` geometry (#614, #1883); `font` is not V1.

If a shorthand contains an unsupported component, keep the supported longhands and emit one
diagnostic.

## 8. Values, units, and colors

### 8.1 Lengths

- absolute: `px`, `cm`, `mm`, `in`, `pt`, `pc`, `q`
- font-relative: `em`, `rem`, `ex`, `ch`
- viewport: `vw`, `vh`, `vmin`, `vmax`, and the small/large/dynamic forms `svw`, `svh`, `svmin`,
  `svmax`, `lvw`, `lvh`, `lvmin`, `lvmax`, `dvw`, `dvh`, `dvmin`, `dvmax`, all through one table
  (`viewport_units.hpp`) so layout, grid and `@media` agree; `vi`/`vb` are not in V1.
- percentage: resolved by the consumer (layout vs paint) with documented rules
- `calc()` with `+ - * /`, nested `calc()`, and `min()`/`max()`/`clamp()`: constant ones (px, `rem`, numbers, `%`) fold when typed. Over `em`, viewport and `cq*` units they are kept in `width`/`height`, `min-*`/`max-*`, `flex-basis`, margins, padding, insets, gaps, border widths and `font-size`, and re-resolve on a window or container resize. A percentage mixes with px and with those units in the same properties, border widths excepted (`top: calc(30% + 9cqw)`, `width: min(100% - 32px, 480px)`): layout takes it of the basis a plain percentage has there (the containing block; in `font-size` the parent's size), and an indefinite basis makes the declaration behave as unset. A table column with such a width is sized as `auto`. A function whose operands are not a length is diagnosed. Paint places a node's text, image and vector content inside the padding layout applied, so a percentage, unit or math padding moves the content as it moves the box. Grid tracks and other properties take constant ones only. `font-size` in viewport or `cq*` units restyles just the subtrees that use it

### 8.2 Other values

- numbers, integers, angles (`deg`, `rad`, `turn`, `grad`), times (`ms`, `s`)
- colors: named colors, `#rgb`, `#rgba`, `#rrggbb`, `#rrggbbaa`, `rgb()`, `rgba()`,
  `hsl()`, `hsla()`, `transparent`, `currentColor`
- colour functions `light-dark()` and `color-mix()` resolve at computed-value time like `var()`
  (`color_functions.cpp`); `hwb()`/`lab()`/`lch()`/`oklab()`/`oklch()`/`color()` convert to sRGB at parse time (`color_spaces.cpp`)
- relative colour syntax (CSS Color 5 section 2) is supported in those six functions (`color_relative.cpp`): `oklch(from <color> l c h)` resolves the origin in the function's own space and substitutes its channels (keyword, number/percentage, `none`, `alpha`, spaced arithmetic, `calc()`/`min()`/`max()`/`clamp()`; a percentage is of the channel's range). `color-mix()` accepts `srgb`/`srgb-linear`/`oklab`/`oklch`/`lab`/`lch`/`hwb`; an explicit hue method is invalid in V1.
- strings, URLs, identifiers, functions, and gradients (section 11)
- `var()` with fallback and cycle detection

### 8.3 Resolution boundary

`ComputedStyle` stores typed values canonically; its text entries are derived on demand for
Studio/devtools readers (ADR-085 slice 7e). Percentage and `auto` values stay symbolic until
layout; paint-only values resolve at paint time, identically at build time and runtime.

## 9. Custom properties and themes

- Custom properties are inherited by default.
- `var(--name, fallback)` resolves at computed-value time.
- Cycles resolve to the fallback or the property's initial value, with a diagnostic.
- Theme tokens are custom properties defined on `:root` or on a theme scope.
- `@property` registration is parsed and validated (issue #1307): a non-universal `syntax`
  validates and canonically serializes the computed value, supplies `initial-value` as the
  `var()` fallback, isolates descendants under `inherits: false`, and types animation - numeric
  and colour continuous, mismatch or non-continuous discrete, `*`/unregistered untyped (section 11).
- The tokens of the active theme are injected as a generated `:root` rule with origin `theme` (section 9.1).
- Theme token text is parsed to its typed value once when the active theme stylesheet is prepared (ADR-085 slice 6); a declaration whose value is exactly `var(--token)` takes it at computed-value time without reparsing (nested references, relative units and `light-dark()` keep the text fallback), the computed style stores the typed entry and derives its text on demand for Studio/devtools readers (ADR-085 slice 7e), and `append_sheet` remaps the payloads into the combined sheet's tables.
- `background`, `outline`, `border` and the per-side border shorthands expand after substitution when `var()` makes
  the split ambiguous (#1880); other shorthands expand at preparation, so their token must resolve
  to one component value. `var()` inside a quoted string stays literal.
- A reference with no usable value and no fallback follows `unset` semantics and reports
  `TESSERA_CSS_UNRESOLVED_VAR`; every member of a dependency cycle becomes invalid and reports
  `TESSERA_CSS_VAR_CYCLE` (section 15).

### 9.1 Theme asset

The **theme asset** is the JSON file named by `assets.theme` in [`project-config-v1.md`](project-config-v1.md).
Without it, the project has one theme, the built-in `default`, which defines only the reserved chrome
pair (section 9.2).

```json
{
  "schemaVersion": 1,
  "start": "light",
  "themes": {
    "light": { "--color-bg": "#ffffff", "--color-fg": "#111111" },
    "dark":  { "--color-bg": "#101014", "--color-fg": "#f2f2f2" }
  }
}
```

| Field | Type | Required | Meaning |
|---|---|---|---|
| `schemaVersion` | integer | yes | `1`. Any other value is `TESSERA_THEME_VERSION` |
| `themes` | object | yes | Theme id to token map. An id matches `[a-z][a-z0-9-]*` (`TESSERA_THEME_ID`). A token name starts with `--`; a token value is a string holding a custom-property value (section 9). Nested values are not allowed |
| `start` | string | no | Id of the theme active at start. Default `default`. An id not in `themes` and not `default` is `TESSERA_THEME_START_UNKNOWN` |
| `themeVersions` | object | no | Theme id to the theme's own SemVer `MAJOR.MINOR.PATCH`; not a token, never injected. Rules, pins and errors: [`theme-versions-v1.md`](theme-versions-v1.md); an optional sibling `fontPacks` pins the bundled font pack version (section 5 there) |

- The set of theme ids is `default` plus the keys of `themes`. A `themes.default` entry gives the built-in
  theme its tokens. These ids are what `useTheme()`, `setTheme(id)` and the designer's `viewport.set` accept
  ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 7.1).
- Only the active theme's tokens are injected. When the active theme changes, the injected rule is
  replaced and every node whose computed style uses a changed token becomes `StyleDirty`. Declared CSS transitions then run as for any style change ([`animation-v1.md`](animation-v1.md) section 1.1).
- A token defined in some themes but not in all of them is the warning `TESSERA_THEME_TOKEN_MISSING`
  (naming the theme and token); an undefined token resolves through `var()` fallback as usual.
- **Theme and color scheme are independent.** `prefers-color-scheme` reports the operating-system
  preference (`light` or `dark`; in the designer, the viewer's `colorScheme` input), never the active
  theme id, and changing the theme does not change it. A project that wants one theme per scheme writes
  `@media (prefers-color-scheme: dark)` rules, or calls `setTheme` from an effect that depends on
  nothing but its own state; the framework does not link them automatically in V1.
- The compiler embeds the asset in the generated program; changing it needs a rebuild, and the designer
  reloads it on `asset.update`.
- The embedded form is the versioned theme asset blob of
  [`compiled-stylesheet-v1.md`](compiled-stylesheet-v1.md) section 11; the runtime loads it without
  parsing JSON.

### 9.2 Reserved chrome tokens

Two custom properties are reserved because the framework reads them before a render tree exists
(launch artifact, loading screen, window chrome):

| Token | Built-in `default` value | Used by |
|---|---|---|
| `--window-background` | `#ffffff` | P0 launch artifact, P2 loading screen background, system-bar tint |
| `--window-foreground` | `#111111` | loading mark/foreground, light/dark title-bar and system-bar glyphs |

- Values must be plain, fully opaque colours (named, `#hex`, `rgb()`, `rgba()` with alpha 255,
  `hsl()`); `var()`, `calc()`, percentages and lengths are `TESSERA_CHROME_THEME_VALUE` at build
  time, because the pair is resolved from the theme asset before the style engine runs.
- The built-in `default` theme defines both tokens, so a project without a theme asset always has a
  coherent pair. A project theme may override either or both per theme; defining only one is
  `TESSERA_THEME_TOKEN_MISSING` and the other falls back to the built-in value.
- Artifact generation, `window.appearance` and chrome timing are normative in
  [`window-chrome-v1.md`](window-chrome-v1.md).

## 10. At-rules

| At-rule | V1 | Notes |
|---|---|---|
| `@media` | yes | width/height/resolution, orientation, `prefers-color-scheme`, `prefers-reduced-motion`, `device-posture`, `horizontal-/vertical-viewport-segments` ([ADR-074](../../decisions/ADR-074-stylesheet-environment-w3c-names-and-tessera-prefix.md)) |
| `@supports` | yes | property/value support checks against the registry |
| `@layer` | yes | layer order; unlayered author rules win |
| `@font-face` | skip | not read (no diagnostic); font loading is [ADR-006](../../decisions/ADR-006-text-stack.md), V1 uses committed fonts |
| `@keyframes` | yes | parsed into the sheet; the animation runtime samples at fixed timestep |
| `@starting-style` | yes | rules prepare with the `starting_style` flag and join the starting style cascade only (CSS Transitions Level 2, issue #1313); a node entering the rendered tree transitions from it |
| `@import` | build-time | inlined at prepare through an `ImportResolver` (`prepare_stylesheet(source, registry, PrepareOptions)`): `layer`/`layer(name)`, `supports()` and a media list wrap the rules, a file imported twice is inlined once at its first position, a late, malformed, unresolved or cyclic import is a `TESSERA_CSS_IMPORT_*` diagnostic, never a silent drop ([ADR-141](../../decisions/ADR-141-css-import-scoped-sheets-isolation.md) section 1, [`compiled-stylesheet-v1.md`](compiled-stylesheet-v1.md) section 9) |
| `@container` | V1 (engine) | `(min-/max-)width/height/inline-size/block-size` and range form, joined with `and` or with `or` (not mixed, no nested groups) or one condition under `not` (a container name may precede it), optional container name; `style()`, `scroll-state()` are diagnosed; `container` shorthand expands to `container-name`/`container-type`; `cqw`/`cqh`/`cqi`/`cqb`/`cqmin`/`cqmax` resolve against the nearest ancestor `container-type: size \| inline-size` content box (a matching `container-name` is not required for units) from the last published layout; with no eligible container, or a block-axis unit on an `inline-size` container, the declaration is invalid and behaves as unset (never a viewport fallback); writing mode is horizontal only, so `cqi`/`cqb` are width/height; a container's own units resolve against its ancestor. A sheet using a unit opens the settle loop even with no `@container` rule, and a container resize re-lays-out descendants that use one. Lengths resolved outside the layout tree (table/grid track and cell sizes, `font-size`, `transform`) do not accept `cq*`. Rules apply against the nearest ancestor with `container-type: size \| inline-size` (and a matching `container-name`); a container is not styled by its own query. Inline-size containers answer width only, and size containment applies: a contained axis left `auto` sizes from the container, not its descendants (`inline-size` contains the inline axis, `size` both), which is what keeps a self-referencing query loop-free; an authored length is never overridden. Re-resolution on a size change is the engine observer of the settle loop ([layout-observation.md](../design/layout-observation.md) section 5.4): a crossed condition, or any container resize when the sheet uses `cq*`, restyles |
| `@property` | yes | name, `syntax`, `inherits`, `initial-value` read and validated into `PreparedStyleSheet::property_registrations`; a non-universal syntax validates and canonically serializes its computed value, a mismatched value is guaranteed-invalid, `var()` falls back to `initial-value` when there is no inline fallback, and `inherits: false` isolates descendants; a non-universal registration types transitions and keyframe animation by its syntax (continuous for numeric/color types, discrete for mismatched or non-continuous types), while `*` and unregistered custom properties keep the untyped path (section 9) |
| `@scope` | yes | `@scope (<start>) [to (<end>)]`, or prelude-less `@scope { }` (transparent: the scope is the whole sheet, an attached sheet's root); `:scope` is the nearest `<start>` match inside a region (rewritten to `:is(<start>)` when the sheet resolves) and otherwise the attachment root or the tree root; a rule applies only inside the region, and `@layer`/source order are unchanged (issue #622, [`theme-scoping.md`](../design/theme-scoping.md)) |
| `@page`/`@namespace`/`@charset` | no-op | parsed and ignored |

Unknown at-rules are preserved and skipped with a diagnostic. In the V1 column, `Later` has the meaning given in the section 11 legend; `parse` means parsed with no semantic effect.

## 11. Compatibility matrix

Legend: **V1** = implemented semantics; **Parse** = parsed/preserved, no semantic effect;
**Later** = planned after V1; the release is not specified. Per registered longhand, with its consumer and proving test, see [`stylesheet-property-status-v1.md`](stylesheet-property-status-v1.md). V1 names, one per line, in [`stylesheet-v1.properties.txt`](stylesheet-v1.properties.txt), kept in sync by a test.

| Area | V1 semantics | Later |
|---|---|---|
| Box model | `display` (block/flex/grid/grid-lanes/none/list-item), `width/height/min/max`, `margin`, `padding`, `border`, `box-sizing` (default `content-box`, as in CSS), `aspect-ratio`, `overflow`, `field-sizing` (`fixed`, `content`; `content` makes a `TextArea` a measured leaf, see [layout-observation.md](../design/layout-observation.md) section 6.3) | table, multi-column |
| Scrolling | `overflow`, `scroll-behavior`, `overscroll-behavior`, `overscroll-effect`, `overflow-anchor`, `scrollbar-gutter`; `animation-timeline: none | scroll() | scroll(x) | scroll(y)` scrubs an animation against the frame pipeline's root scroller (the shallowest registered scroll container; it applies on top of the `animation` shorthand, and a scrubbed animation with no duration spans the whole range); `view() | view(x) | view(y) | view(block) | view(inline)` scrubs against the subject's own cover progress through its nearest scrollport (else the viewport; block=Y/inline=X, writing-mode-free); `animation-range: <start> <end>?` narrows either to a part (`%` or `px`, and on `view()` the phases `cover`, `contain`, `entry`, `exit`, `entry-crossing`, `exit-crossing`), holding the first and last frame outside it; `scroll-snap-type/align`, `scroll-margin*` and `scroll-padding*` bound to the controller (a drag released slowly or a fling at rest settles on the nearest snap position; a wheel notch or keyboard step settles on the next position in the direction of travel, never the nearest behind it; [`scroll-and-gestures-v1.md`](scroll-and-gestures-v1.md) section 3.2); `scroll-snap-stop: always` caps a directional wheel/key settle at the first such position past the gesture origin; `scroll_into_view` (focus, `scrollIntoView`, automation) expands the revealed rect by `scroll-margin*` and shrinks its window by `scroll-padding*` (percentages against the scrollport extent) | named timelines and `timeline-scope`; a fling is not steered to a snap position while it flies, and `scroll-snap-stop` does not constrain the drag/fling nearest settle; `allow_chain` is derived from `overscroll-behavior`, there is no `scroll-chain` property |
| Flex | direction, wrap, grow/shrink/basis, justify/align, gap, order | baseline edge cases |
| Grid | `display: grid`, `grid-template-columns/rows` (lengths, percentages, `fr`, `auto`, `min-content`/`max-content`, `minmax()`, `repeat(<integer>, ...)`, `repeat(auto-fill/auto-fit, ...)`), item `grid-column`/`grid-row` (line numbers and `span n`), `gap`, `justify-items`/`justify-self`, `align-items`/`align-self`, `justify-content`/`align-content`, `grid-auto-flow` (`row`, `column`, `dense`), `grid-auto-columns`/`grid-auto-rows`, named lines, `grid-template-areas`/`grid-area`, the `grid-template` shorthand, `fit-content()`; full value list in [`grid-v1.md`](grid-v1.md) | subgrid |
| Grid lanes | `display: grid-lanes`, `grid-template-columns` (the lane axis), `repeat(auto-fill/auto-fit, ...)`, `column-gap`, `row-gap`, `justify-items`/`justify-self`, `order`; one measure per item, shortest-lane placement; full rules in [`grid-lanes-v1.md`](grid-lanes-v1.md) | spanning across lanes, subgrid, dense packing |
| Positioning | `static`, `relative`, `absolute`, `fixed`, `sticky` (both axes, length or percentage insets; [scroll-and-gestures §6](scroll-and-gestures-v1.md#6-sticky-anchoring-and-focus)); `anchor-name` and `position-anchor` are validated and computed only | anchor positioning |
| Paint | `background-color`, `border-radius`, `border-color/width/style` (a `dashed`/`dotted` side paints as segments along its edge, rounded by the border box's corner clip), `box-shadow`, `text-shadow`, `opacity`, `color`, `background-image` as a list of `linear-gradient()`/`radial-gradient()`/`conic-gradient()` layers (each with a `repeating-` form) and the `background` shorthand, `background-image: url()` (one asset on its own), `background-clip: text` ([design](../design/background-clip-text.md)), `backdrop-filter` (`blur`, `saturate`, `brightness`, `contrast`; [`glass-v1.md`](glass-v1.md)), `mask-image` as a list of gradients or one `url()` image (alpha mask of an isolated layer; border box, unrounded; [`offscreen-layers.md`](../design/gpu/offscreen-layers.md) 5.2) with `mask-size`, `mask-position`, `mask-repeat`, `mask-mode`, `mask-origin`, `mask-clip`, `mask-composite` and the `mask` shorthand (each with a `-webkit-` alias, one computed value), `filter` as `none` or a list of `blur()`, `drop-shadow()` and the colour functions, whose arguments may be context-free `calc()`/`min()`/`max()`/`clamp()` (isolated layer post-process, 5.2d), `mix-blend-mode` as one keyword (`normal` initial; the separable modes and `hue`/`saturation`/`color`/`luminosity` blend the element's isolated group with the backdrop, [offscreen-layers.md](../design/gpu/offscreen-layers.md) 5.2g; a backend without the blend composite falls back to `normal`, counted), `fill`, `stroke`, `stroke-width`, `stroke-linecap`, `stroke-dasharray`, `stroke-dashoffset` and `d` on `Path` (`PaintKind::Vector`): the paint longhands are inherited with empty initials so an undeclared value keeps the Path's SVG paint; `fill`/`stroke` take a colour, `none` or `currentColor`, `stroke-width` a non-negative px length or bare number, `stroke-linecap` `butt`/`round`/`square`, `stroke-dasharray` `none` or 1-16 non-negative px lengths/bare numbers, `stroke-dashoffset` a px length or bare number; `d` takes absolute path data (M/L/H/V/C/S/Q/T/Z, arcs refused) and replaces the embedded geometry, and is not inherited; overrides derive the decoded shape paint and use an override-distinct texture key, and a dashed/morphing path is painted live rather than per-node cached ([`stylesheet-property-status-v1.md`](stylesheet-property-status-v1.md); #1883 slice 6, #1322) | `url()` mixed with gradients, `mask-border`, general `clip-path`, lens/refraction |
| View transitions | `::view-transition-*(root)` and `::view-transition-*(<name>)`, `circle()/inset()/ellipse()` `clip-path` on those pseudos only, `--vt-*`; `view-transition-name` (`none | <ident>`), `view-transition-fit` (`auto | fill | cover | contain`) and `view-transition-clip` (`none | common-ancestor`) on shared elements | filters/masks; see [`view-transitions-v1.md`](view-transitions-v1.md) |
| Typography | `font-family/size/weight/style`, `line-height`, `letter-spacing`, `word-spacing` (additive per painted ASCII space U+0020 on both measure paths; [`text.md`](../design/text.md) section 6.4), `text-align`, `text-align-last` (the last line only), `text-transform` (`none`, `uppercase`, `lowercase`, `capitalize`; ASCII 1:1 mapping in [`text.md`](../design/text.md) section 6.5), `white-space` (`normal`, `nowrap`, `pre`, `pre-wrap`, `break-spaces`; mode semantics in [`text.md`](../design/text.md) section 6.1), `white-space-collapse` (`collapse`, `preserve`; edge blanks of inline pieces survive under `preserve`, [`text.md`](../design/text.md) section 6.1), `text-decoration` and its longhands, `vertical-align` (`baseline`, `sub`, `super`, length; [`text-decoration.md`](../design/text-decoration.md)), `text-overflow` (`clip`, `ellipsis`; one value only, paint-side truncation in [`text.md`](../design/text.md) section 6.3), `overflow-wrap`, `word-break`, `text-indent`, `text-wrap`, `line-clamp` (applied) and `hyphens` (parsed only), all in [`text-line-flow.md`](../design/text-line-flow.md), `font-feature-settings`, the `font-variant-*` longhands (ligatures, numeric, caps, east-asian, position, alternates), the `font-variant` shorthand (applied by the shaper through OpenType features only; `small-caps` is drawn `smcp`, never synthesized at reduced size, so a face without the feature leaves the run unchanged; non-zero `letter-spacing` starts optional ligatures off; [`text.md`](../design/text.md) section 3), and `@font-feature-values` name resolution for the alternates functions (a name declared for the element's computed family maps to the same tags the integer form selects, `styleset` names to `ss01..20`; an unknown name or one declared for another family selects nothing; [`text.md`](../design/text.md) section 3), and per-span features (a `<span>` inside a Text whose `font-feature-settings`/`font-variant-*` differ is measured and painted as its own feature run, [`text.md`](../design/text.md) section 3) | justification |
| Generated content | `counter-reset`, `counter-increment`, `counter-set` with CSS Lists 3 scope; `content` as `normal`, `none`, quoted strings and `counter()`/`counters()` with the built-in styles; `::marker` for outside markers; `display: list-item` ([`counters.md`](../design/counters.md)) | `@counter-style`, `::before`/`::after` boxes, `attr()`/`url()`/quote keywords in `content` |
| Transforms | `transform` functions `translate`, `scale`, `rotate`, `skew`, `matrix` (2D affine), `transform-origin` and the individual `translate`/`rotate`/`scale` properties | 3D, `perspective`, `transform-style`, `backface-visibility` || Transitions | property/duration/timing/delay, fixed-step sampling, `@starting-style` entry transitions | spring physics |
| Animations | `@keyframes`, iteration, direction, fill-mode, `animation-timeline: scroll(<axis>)` against the root scroller and `view(<axis>)` cover against the nearest scrollport, `animation-range` (see Scrolling) | named timelines |
| Interaction | `cursor` (keyword grammar and the native-pointer contract: [`window-chrome-v1.md`](window-chrome-v1.md) section 8.5), `pointer-events`, `user-select` (auto/none/text/all/contain), `:hover/:active/:focus/:focus-visible/:focus-within`, `:has()`, `outline` (+`-width/-style/-color/-offset`) and `caret-color` (painted); `scrollbar-width/-color` are consumed by the overlay scrollbar (interaction-defaults-v1 section 7.4); `object-fit/-position` are painted; `touch-action` gates gesture pan and pinch: the pump intersects the hit node and its ancestors, a refused direction scrolls nothing and a refused pinch emits no gesture (`manipulation` = pan-x pan-y); `accent-color` publishes the inherited engine-owned `--tessera-accent-color` signal (`auto`, the initial, publishes nothing and leaves the widget's theme `--accent`; a declared colour or `currentColor`, resolved against the element's `color`, is published and wins in the library's Checkbox, Radio, Switch, Range and Progress fills/borders); `will-change`, `resize` and `appearance` are validated and computed only | `float`/`clear` (the layout engine has no float layout), multi-column (`columns`, `column-count`, `column-width`, `column-rule`: needs a fragmentation engine), dashed/double outline lines |
| Responsive | viewport media queries, rem/vw/vh, `@container` size queries with `container-type`/`container-name`/`container`, container query length units (`cqw`/`cqh`/`cqi`/`cqb`/`cqmin`/`cqmax` against the nearest eligible ancestor container; no eligible ancestor makes the declaration invalid, never a viewport fallback) | container style/scroll-state queries |
| Colors | named/hex/rgb/hsl/hwb/lab/lch/oklab/oklch/`color()` (converted to sRGB, chroma-reduced gamut map)/currentColor/transparent, relative colour syntax (`from <color>`, section 8.2), `light-dark()`, `color-mix()` in `srgb`/`srgb-linear`/`oklab`/`oklch`/`lab`/`lch`/`hwb` | wide-gamut output, `color-mix()` in `hsl`/`xyz`/predefined spaces, explicit hue methods and `in <space> relative` |
| Custom properties | `var()`, `env()` (standard and `--tessera-` names, ADR-074; the hinge angle only in paint properties), inheritance, fallback, cycles, `@property` typed values, `initial-value` fallback, `inherits: false`, typed animation/transition of non-universal registered properties (section 9) | `calc()` interpolation across different units |
| Layout direction | `direction` (`ltr`/`rtl`, inherited, per node); physical properties (`left`, `right`, `margin-left`, ...) stay physical; the logical inline-axis properties `margin-inline-*`, `padding-inline-*`, `inset-inline-*`, `border-inline-*` and `text-align: start/end` mirror with the computed direction (section 11.1); the cascade publishes `--tessera-dir-sign` (`-1` where `direction` is `rtl`, absent otherwise; engine-owned, a declaration of it is overwritten) so a glyph can mirror by `scaleX(var(--tessera-dir-sign,1))` | scroll and overscroll mirroring (offsets, scrollbars, overscroll effects stay physical) |
| Component parts | `part` attribute, `::part(<ident>+)` with the pre-`::part` compound matching the component instance, `@supports selector()` (section 6.3); isolation boundary (ADR-141 section 3) blocking global rules and supporting `:host`/`:host()`/`::slotted()` on marked content | shadow DOM, `exportparts`, `:host-context()` |

**V1 decisions for the Scrolling row (decided 2026-11-13 with issue #248; the code matches):**

- `scroll-behavior: auto | smooth` is a non-inherited runtime input for the scroll controller.
  Programmatic scroll (`scroll_to_programmatic`/`scroll_by_programmatic`) jumps for `auto` and
  starts a fixed-step exponential approach for `smooth` (time constant 0.1 s, 0.5 px settle;
  reduced motion clamps every smooth request to a jump) — [`scroll-and-gestures-v1.md`](scroll-and-gestures-v1.md) section 2.
  `allow_chain`: at a clamped edge a container passes the leftover wheel delta to its nearest
  scrollable ancestor only for `auto`; `contain` and `none` drop it (there is no CSS `scroll-chain`
  property) and do not animate past the edge (animation-v1 section 7).
- `overscroll-effect: none | glow | stretch | bounce | platform` is non-inherited, uses the
  `OverscrollEffect` names of [`animation-v1.md`](animation-v1.md) section 7, and has no `auto`
  keyword: the initial request is `stretch` for touch, pen and trackpad and `none` for a notched wheel (a rule by input kind, [`interaction-defaults-v1.md`](interaction-defaults-v1.md) section 7.1; the registry still reads `platform` until the implementation slice); `platform` is an explicit opt-in the HAL profile resolves. `none`, or a
  non-`auto` `overscroll-behavior`, suppresses the effect; the stretch/bounce state is that spec slice.
- `overflow-anchor: auto | none` (CSS Scroll Anchoring 1, issue #1861) is non-inherited: `auto`
  restores the visible anchor child's position when content above changes size; `none` opts out.
- `scrollbar-gutter: auto | stable` is non-inherited and the one scroll property that is layout
  input: `stable` reserves the 8 px overlay scrollbar width on the inline-end edge inside the
  content box, so its children narrow by that width even while no scrollbar is painted.
- An invalid value of any of these is one `StyleDiagnosticKind::UnsupportedValue` per
  declaration and the declaration is dropped, so the computed value stays at its initial; a `var()`
  reference survives parsing and is judged after substitution. `@supports` shares the grammar.

**V1 decisions for the Paint/Transforms rows (decided 2026-11-10; the code matches):**

- `z-index` orders painting (ascending) and hit testing (descending); ties keep child order;
  `auto`/invalid is 0. Stacking is per parent (siblings only); V1 has no stacking contexts, because
  isolating opacity/transform needs offscreen layers the batched renderer does not have.
- `transform` and `transform-origin` (default `50% 50%`) resolve to a node matrix
  (`translate`, `scale`, `rotate`, `skew`, `matrix` and the axis variants, left to right as in
  CSS); an invalid value means no transform. Hit testing and node boxes follow the matrix. The
  individual `translate` (1-2 lengths), `rotate` (an angle, or `z <angle>`) and `scale` (1-2
  numbers or percentages) compose as translate, rotate, scale, then the list, in one origin.
  3D forms (`*3d`, `perspective`, a z value, `rotate: x|y`) are unsupported and reported.
- A sink that reports `PaintSink::supports_transform()` (the Batched2D GPU sink) paints transformed
  subtrees under the real matrix; overflow clips inside them map through scale/translate/quarter-turn
  frames and are dropped under other rotations or skews. The damage-clipping wrapper forwards the
  matrix and replays commands under each device-space region; the CPU sink paints the AABB.
- `box-shadow` takes up to 4 comma-separated shadows (offset, blur, spread, color), outer or
  `inset`. Blur is a 3-8 layer Gaussian-matched stack; an outer shadow is clipped to the rounded
  border box and an inset one paints inside it, above the background and below the content
  ([`box-shadow-clipping.md`](../design/gpu/box-shadow-clipping.md)). `text-shadow` takes up to 4
  `[<color>? <x> <y> <blur>?]` layers (no spread, no `inset`), each painted behind every run's
  glyphs without changing layout or the ink box ([`text-shadow.md`](../design/text-shadow.md)).
- `background-image` is a comma-separated **layer list** (CSS Backgrounds 3 section 2.1, #614): each
  layer is a `linear-gradient()` or `none`, painted bottom to top (the last layer first, the first on
  top); the `background` shorthand puts the colour on the final layer only. One `url()` is accepted
  only on its own; in a list with gradients it is rejected with a diagnostic
  ([`background-layers.md`](../design/background-layers.md)).- Value forms V1 ignores on a recognised property (3D `transform`, any
  `backdrop-filter` function other than `blur`/`saturate`/`brightness`/`contrast`, any `filter` function but the ten of CSS Filter Effects 1 without `url()`) produce a
  `StyleDiagnosticKind::UnsupportedValue` diagnostic per declaration and stay in the AST, like
  other unsupported declarations (below).
- `FramePipeline::sync_style` (between layout and `finish_frame`) copies these values onto the
  scene; nothing in a production loop calls it yet.

### 11.1 Logical properties and the direction contract

`direction` is inherited and stored on every computed style; layout resolves it per node
(`YGDirectionLTR`/`YGDirectionRTL`, [`layout.md`](../design/layout.md) section 6). A node's logical
longhands resolve against its own computed `direction`, so the same stylesheet mirrors between LTR
and RTL layouts.

| Group | Longhands | Shorthands |
|---|---|---|
| Margin | `margin-inline-start`, `margin-inline-end` | `margin-inline` (1-2 values) |
| Padding | `padding-inline-start`, `padding-inline-end` | `padding-inline` (1-2 values) |
| Insets | `inset-inline-start`, `inset-inline-end` | `inset-inline` (1-2 values) |
| Block axis | (none: spellings of the `top` / `bottom` longhands) | `inset-block`, `margin-block`, `padding-block` (1-2 values) and their `-start`/`-end`; horizontal writing mode only |
| Border | `border-inline-start/end-width/style/color` | `border-inline-width/style/color` (1-2 values), `border-inline-start`, `border-inline-end` (`<width> \|\| <style> \|\| <color>`) |

- The inline-start side is the physical `left` in LTR and the physical `right` in RTL; inline-end is
  the other side. Layout collapses the longhands to `Start`/`End` edges, resolved
  against the node's own direction; paint applies the same mapping to the `border-inline-*` colors
  and to `text-align`.
- Physical properties are unchanged: `left`/`right`, `margin-left`/`-right` and the like always mean
  the physical side, so mirroring is opt-in per property instead of implicit.
- A declared logical longhand wins over the physical longhand that maps to the same side; an
  undeclared one leaves the physical value (or its initial) in effect. Logical longhands therefore
  store no initial value and are absent from `ComputedStyle` until declared; `initial`/`unset` on a
  logical longhand removes the override rather than forcing the physical initial value.
- `text-align: start | end` mirror with `direction`; `left`/`right` stay physical and `center` is
  unchanged. `justify` is not implemented and falls back to the logical start (see
  [`text.md`](../design/text.md) section 6).
- `border-inline-start`/`border-inline-end` reset omitted components to their initial values (`0`,
  `none`, `currentColor`), as shorthands do.
- The logical mapping assumes the V1 horizontal writing mode. Vertical writing modes are parsed but
  not laid out ([`layout.md`](../design/layout.md) section 6).
- Scroll and overscroll mirroring (offset direction in pointer/wheel input, scrollbars, overscroll
  effects) is **not** part of this contract and stays Later; V1 scroll offsets are physical in both
  directions. Locale-driven mirroring uses the resolved base direction ([`i18n-v1.md`](i18n-v1.md)
  sections 4 and 8.1).

Unsupported declarations (recognized CSS that V1 does not implement; distinct from the parser's
"unknown property" report in section 5.3) are **not** silent: they produce one diagnostic per
`(rule, property)` and are kept in the AST for forward compatibility.

**V1 decisions for the Interaction and `aspect-ratio` rows (decided 2026-11-13; issue #247; the code
matches):**

- `pointer-events: auto | none` (initial `auto`, inherited): `none` removes the node itself from
  pointer hit testing, so hover, active, pointer capture, click synthesis and wheel dispatch land on
  whatever is behind it; the subtree is still searched, so a descendant with an explicit `auto` is
  hit again, exactly as in CSS. Painting, keyboard focus, the focus order and the accessibility tree
  are unchanged: `pointer-events` is not `display`/`visibility` and never hides a node from
  assistive technology. The resolved value is copied onto the scene node by
  `style::sync_interaction_style` (`tests/unit/interaction_style_tests.cpp`).
- `user-select: auto | none | text | all | contain` (initial `auto`, inherited): `none` blocks starting a text
  selection at the node and in its subtree (drag-select included), `text` allows it, `auto` keeps the
  default (static text is selectable), `all` selects the whole element's text on a press, and
  `contain` declares a selection scope (interaction-defaults-v1 section 4): a press behaves like
  `text`, and Ctrl+A selects the contain run's text. An editable `TextInput`/`TextArea` always allows selection, whatever an ancestor's `none` says, as in CSS. `Node::text_selection_allowed()` exposes the resolved policy and `text::SelectionController` (`tests/unit/selection_controller_tests.cpp`) is the static-text consumer for all five values; `tests/unit/interaction_style_tests.cpp` covers the editable one.
- `aspect-ratio: auto | <number> | <number> / <number>` (initial `auto`, not inherited): layout maps
  a positive numeric ratio into the resolved layout style's aspect ratio, so a box with one `auto` dimension gets the
  other from the ratio; an explicit `width` or `height` wins over the ratio, as in CSS. Both ratio
  terms must be positive. `auto` (and an unsupported value) has no effect. The registry entry is
  what makes `@supports (aspect-ratio: 1/1)` true and gives the property its initial value
  (`tests/unit/layout_tests.cpp`, `tests/unit/interaction_style_tests.cpp`).
- `pointer-events` accepts only `auto` and `none`; any other keyword (the SVG-only set:
  `visiblePainted`, `fill`, `stroke`, `bounding-box`, ...) is recognized but unsupported.
  `user-select` accepts `auto`, `none`, `text`, `all` and `contain`; any other keyword is
  recognized but unsupported. Unsupported forms produce one `StyleDiagnosticKind::UnsupportedValue` per rule and
  property and stay in the AST (section 11's rule above), and the consumer falls back to the default
  behaviour (`auto`, selectable) instead of silently blocking input.

## 12. Integration

- **StyleNode**: `tag`, `id`, `classes`, attributes, `part` names and the nearest component host, parent/siblings, pseudo-state bits, inline style, theme scope. Selector attribute names and captured attribute names are symbols; attribute values stay text (ADR-086 slice 86e).
- **Layout**: `ui/layout` reads layout longhands and resolves them to formatting-context style ([ADR-143](../../decisions/ADR-143-layout-formatting-contexts.md)). See
  [`layout.md`](../design/layout.md).
- **Paint**: the batched 2D renderer reads paint longhands and produces quads/SDF/text. See
  [`renderer.md`](../design/renderer.md).
- **Text**: text longhands feed shaping/line breaking. See [`text.md`](../design/text.md).
- **Input**: the input pseudo-state dispatcher updates `:hover`, `:active`, `:focus`,
  `:focus-visible`, `:focus-within`, `:disabled`, `:checked`. See [`input.md`](../design/input.md).
- **Animation**: the fixed-step loop samples transitions/keyframes and writes animated values
  into the computed style before layout/paint. See [`animation-v1.md`](animation-v1.md) and
  [`animation.md`](../design/animation.md).
- **Scrolling**: `overflow`, `scroll-behavior`, `overscroll-behavior`, `overscroll-effect`, `overflow-anchor`, and
  `scrollbar-gutter` feed the runtime; overscroll is visual only and anchoring adjusts the offset after layout. See [`scroll-and-gestures-v1.md`](scroll-and-gestures-v1.md).
- **Compiler**: build-time CSS is prepared (media-independent) and serialized as a blob, see
  [`compiled-stylesheet-v1.md`](compiled-stylesheet-v1.md); generated
  C++ references compiled rule ids, not a second parser.

## 13. Determinism

- Stable source order and stable selector order (no hash-map iteration).
- Fixed viewport, DPI, `rem` base, and font metrics in golden mode.
- No wall clock in style computation.
- Media query evaluation uses the fixed viewport/color-scheme/reduced-motion inputs.
- Identical inputs must produce byte-identical `ComputedStyle` dumps in tests.

## 13.1 Dirty and invalidation

Style is the first dirty domain in the runtime pipeline. See
[`dirty-rendering.md`](../design/dirty-rendering.md) for the full model.

- A class/id/attribute/inline-style/part/theme change marks the node `StyleDirty`. An inline custom property (`style={{ "--w": width }}`) is an inline-style change: marked only when its text changed, inherited by descendants, visible to the stylesheet rules of the node that carries it (`width: var(--w)`; the node's inline custom properties join the cascade before `var()` resolves, and such a node skips the style memo), and split into layout/paint on the resolved values ([ADR-113](../../decisions/ADR-113-dynamic-style-values-via-custom-properties.md)).
- The input pseudo-state dispatcher marks `StyleDirty` for `:hover`/`:active`/`:focus`/
  `:focus-visible` changes before style resolution.
- The resolver computes the new `ComputedStyle`, then compares the layout and paint groups with
  the previous values:
  - layout group changed -> `LayoutDirty`
  - paint group changed -> `PaintDirty`
  - either -> `RenderDirty`
- Descendants are invalidated only for subtree-affecting changes (visibility, `display:none`,
  transform/clip, theme scope).
- The scroll runtime inputs (`scroll-behavior`, `overscroll-behavior`, `overscroll-effect`) are not
  layout or paint inputs, and neither is `overflow-anchor` (read by the layout apply when it
  re-anchors); `scrollbar-gutter` is layout input, so changing it invalidates layout and moves boxes.
- Selector indexes and cached computed styles are invalidated by the change class, not by a
  global rebuild.
- `:hover` chains are recomputed on scene changes, not only on pointer motion.
- `dirtyRendering=off` (see [`runtime-config-v1.md`](runtime-config-v1.md) section 5.4) forces a
  full rebuild for debugging; it must produce identical pixels.

## 14. Performance

- Selector index: id → class → tag buckets; right-to-left matching.
- Inline style and `:root` tokens are cached separately.
- `ComputedStyle` cached per `(node, pseudo-state, theme-scope)`; invalidated by style dirty
  flags, class/id/attribute changes, and theme changes.
- Precomputed shorthand expansion and property ids; no string comparisons in the hot path.
- Target: style resolution for 10k nodes with 1k rules in a single-digit millisecond budget on
  desktop; measure and record in benchmarks.
- No allocations in the steady-state per-frame path after warm-up.

## 15. Diagnostics

```text
TESSERA_CSS_PARSE_ERROR         invalid token/structure
TESSERA_CSS_UNKNOWN_PROPERTY    parsed, no semantic effect
TESSERA_CSS_INVALID_VALUE       value rejected for the property
TESSERA_CSS_UNSUPPORTED_SELECTOR selector parsed but not matched
TESSERA_CSS_UNSUPPORTED_AT_RULE  at-rule parsed but skipped
TESSERA_CSS_VAR_CYCLE           custom-property cycle
TESSERA_CSS_UNRESOLVED_VAR      missing variable with no fallback
TESSERA_CSS_MEDIA_UNSUPPORTED   media feature not implemented
TESSERA_CSS_UNDECLARED_PART     `::part(name)` of a part a library component does not declare
```

Diagnostics carry source file, line/column, rule selector, and property. Build-time diagnostics
fail the build only when configured to do so; runtime diagnostics go to the dev overlay.

## 16. Testing

- Parser corpus: valid/invalid tokens, escapes, comments, strings, functions.
- Selector corpus: specificity, combinators, structural pseudo-classes, `:not/:is/:where`.
- Component parts: the corpus is listed in [`component-parts-v1.md`](component-parts-v1.md) section 8.
- Cascade corpus: origins, `!important`, inline vs stylesheet, layer order, source order.
- Custom properties: fallback, inheritance, cycles, theme overrides.
- Property matrix: parse/validate/shorthand expansion/computed values.
- Determinism: repeated runs produce identical dumps; rule order is stable.
- Golden layout/paint: style → layout → render on the headless path.

## 17. Open questions

- ~~Build-time precompilation format~~ decided by [ADR-048](../../decisions/ADR-048-precompiled-embedded-stylesheets.md): versioned binary blob, see [`compiled-stylesheet-v1.md`](compiled-stylesheet-v1.md).
- Whether to adopt a mature parser (for example `libcss`) behind `CssParser` if full syntax
  coverage becomes a maintenance burden. Decision must be recorded in a follow-up ADR.
- CSS nesting and `@container` evaluation order and invalidation. `:has()`/`@scope` are decided and implemented ([`theme-scoping.md`](../design/theme-scoping.md)).
- Window-wide theme switch effects use view transitions (`view-transitions-v1.md`), not per-token
  animation; the update recalc suppresses style transitions.
