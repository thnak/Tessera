# ADR-141: CSS `@import` resolved at build time, stylesheets attached to subtrees, a real isolation boundary for untrusted units, and typed style values before V1

- Status: Accepted
- Date: 2026-12-15
- Area: styling
- Issues: #1803
- Amends: ADR-048
- Evidence: Accepted (owner, 2026-12-15); sections 1-3 landed as #1804/#1805/#1806, section 4's unit loading and caching as #1799 ([genui-spike.md](../docs/design/genui-spike.md#101-run-time-css-and-unit-imports-1799)); section 5 is the remaining ADR-085 V1 work.
- Related: [ADR-016](ADR-016-stylesheet-engine.md) (stylesheet engine),
  [ADR-048](ADR-048-precompiled-embedded-stylesheets.md) (precompiled blobs, ordered combination;
  amended by sections 1 and 2), [ADR-085](ADR-085-typed-style-values.md) (typed values; its
  measurement gate is replaced by section 5), [ADR-086](ADR-086-symbols-not-strings.md) (symbols),
  ADR-140 (PR #1803) (the TSX interpreter tier: run-time CSS, trust profiles),
  [ADR-122](ADR-122-generative-ui-sandbox.md) (generative UI),
  [`stylesheet-v1.md`](../docs/specs/stylesheet-v1.md) sections 7 and 10,
  [`compiled-stylesheet-v1.md`](../docs/specs/compiled-stylesheet-v1.md) section 10,
  [`css-isolation.md`](../docs/design/css-isolation.md) (CSS modules),
  [`theme-scoping.md`](../docs/design/theme-scoping.md) (`@scope`, `:has()`)
- Terms: **attached sheet** = a stylesheet whose rules apply only inside the subtree of one node
  (its **attachment root**). **Boundary** = an attachment root that also stops global rules from
  reaching in. **Unit** = an interpreted TSX source (ADR-140).
- History: Accepted (owner, 2026-12-15). Nothing in sections 1 to 4 is implemented; section 5 makes the remaining slices of ADR-085 V1 work.

## Context

The stylesheet pipeline (checked on `main` 311acb8):

```text
CSS text -> tokenizer -> parser (rules, at-rules with prelude text) -> Preparer (validate, at-rules
-> prepared items) -> CompiledStyleSheet / blob v2 -> SceneStyleTree::compute(one sheet, node):
capture, selector match, CascadeTable, inherit, var(), defaults, interned ComputedStyle -> derived memo
-> layout, paint, accessibility, animation
```

Four gaps matter now that the interpreter tier (ADR-140) loads CSS at run time:

1. **`@import` is dropped silently.** `stylesheet-v1.md` section 10 says it is "build-time, resolved
   by the asset/build pipeline", but the parser keeps it as an at-rule, `Preparer::at_rule` has no
   branch for it and no diagnostic, and the compiler does not resolve it. Only TSX-level
   `import "./x.css"` reaches the cascade (the ordered combination of `compiled-stylesheet-v1.md`
   section 10).
2. **One sheet per tree.** Every sheet is merged into one global cascade (`AppHost` combines blobs;
   `SceneStyleTree::compute` takes one `CompiledStyleSheet`). Loading or unloading a unit's CSS would
   rebuild and restyle the whole app.
3. **No isolation.** CSS modules (`.module.css`) rename classes at compile time, which stops name
   clashes but not a global selector (`div`, `[role=button]`, `*`) from styling a unit's content, or
   a unit's rule from styling the app. `@scope` exists as a filter; `:host` and `::slotted` do not.
4. **Values are strings end to end.** ADR-085 slice 1 and part of slice 2 landed (`PropertyId`,
   `ComputedValue`, `find(PropertyId)`, the by-id index), but prepared declarations, the blob,
   `CascadeDeclaration` and the `ComputedStyle` delta carry text. ADR-085's owner decisions of
   2026-12-04 said "every registered longhand is typed before the measurement gate passes, no Raw in
   V1", while its measurement of the same day deferred the storage change (about 2% of a frame).

## Decision

### 1. `@import` is inlined at build time (owner decision 1)

In the compiled tier the build resolves every `@import` and the blob holds the result; nothing
imports at run time.

- Grammar: `@import <url-or-string> [layer | layer(<name>)] [supports(<condition>)] [<media-query-list>];`
  before any other rule except `@charset` and `@layer` statements (CSS Cascade 5). A later
  `@import` is a diagnostic and is ignored, as in browsers.
- Resolution: relative to the importing file; package paths resolve through the same
  `PackageRoot`s as TSX imports. An unresolved file, a cycle, or a path outside the project and its
  packages is a build error naming the import chain (`TESSERA_CSS_IMPORT_*`), never a silent drop.
- Semantics: the imported sheet's rules are inlined at the import position, wrapped in the
  `layer(...)`, `@supports` and `@media` conditions the import carries, so the existing ordering key
  (`stylesheet-v1.md` section 7.2) applies unchanged. A file imported twice is inlined once, at its
  first position (the web rule).
- Interpreted tier: a unit's `@import` is resolved by its host (ADR-140 section 7) under its trust
  profile, with the same inlining semantics; an untrusted unit may import only sources the host
  provides, never a URL.
- `Preparer` gains the missing branch: in a context with no resolver (a test, Studio text with no
  project) an `@import` is a diagnostic, not a silent drop.

### 2. Stylesheets attach to subtrees (owner decision 2)

The cascade takes an ordered **set** of sheets instead of one:

- The global sheets (app and library, combined as `compiled-stylesheet-v1.md` section 10 does
  today) apply everywhere.
- An **attached sheet** applies only to its attachment root and its descendants. Its rules behave as
  if wrapped in `@scope (<attachment root>)`; they keep their own layers, and in the cascade an
  attached sheet sorts after the global sheets at equal origin, layer and specificity (it is the
  later, more specific source), with **scope proximity** (CSS Cascade 6: the nearer scope root wins)
  as the tie-breaker between two attached sheets.
- Attaching or detaching a sheet marks style dirty for that subtree only; the style memo and the
  interner are keyed so that other subtrees keep their computed styles.
- `@scope` gains the forms it lacks today: a prelude-less `@scope { … }` inside an attached sheet
  scopes to the attachment root, and `:scope` matches the scope root.
- The blob format gains a version for attached sheets and the import metadata of section 1
  (`compiled-stylesheet-v1.md` section 5).

Compiled components may use attached sheets too (a component's own `.module.css` can be attached
to its root instead of merged globally); the global merge remains the default for app CSS.

### 3. A real isolation boundary for untrusted units (owner decision 3)

An attachment root can be a **boundary**:

- Global rules do **not** match nodes inside a boundary, except inherited properties, custom
  properties (`--*`) and theme tokens, which cross it so that a unit follows the app's theme, colour
  scheme and font settings.
- Rules of a sheet attached at a boundary do not match nodes outside it.
- `:host` (and `:host(<selector>)`) inside the sheet matches the boundary's root; `::slotted(<sel>)`
  matches app-provided content placed into the unit; `::part` keeps its meaning for styling a
  boundary's named parts from outside.
- Every untrusted unit (ADR-140 section 6) is attached at a boundary. A trusted unit or a compiled
  component may opt into a boundary; without it, an attached sheet is a scoped sheet only.

### 4. Run-time CSS uses the same engine and caches

A unit's stylesheet text is prepared by the same `Preparer` (the interpreted tier links it), its
`.module.css` files are rewritten by the same `css_module` pass at load, and the prepared result is
cached by a cryptographic hash of the text and its import graph, shared by every instance of the
unit (the compile cache of ADR-122 decision 9). An untrusted sheet is limited in size, rule count,
selector complexity and nesting, has no external URLs, and fails as a diagnostic with the previous
sheet kept.

### 5. Typed style values are V1 (owner decision 4)

ADR-085's owner decisions of 2026-12-04 stand and its storage deferral is withdrawn: **every
registered longhand is typed before V1**, with no `Raw` entries. The remaining ADR-085 slices are V1
work in this order: slice 2 (typed delta behind `ComputedStyle`'s API), slice 3 (scalars parsed at
`prepare`, blob v3, which carries section 1 and 2's metadata in the same version bump), slice 4
(consumers by property family), slice 5 (aggregates), slice 6 (typed inline setters from codegen
and typed theme tokens), slice 7 (delete the string tables). The measurement gate of ADR-085 becomes
a regression check rather than a decision gate: a steady frame parses nothing, goldens stay
byte-identical, and the guibench profile must not get slower. Run-time CSS (section 4) parses once
at load into the same typed form. ADR-085 moves to Accepted with this ADR.

## Consequences

- Positive: `@import` works as authors expect and fails loudly when it cannot; a unit's CSS loads and
  unloads without restyling the app; generated and plugin UI cannot restyle the app or be broken by
  it, yet still follow the theme; one typed value form from prepare to paint.
- Negative: the cascade gains a sheet set, an attachment test per rule and a proximity key; the
  memo and invalidation become subtree-aware; the blob format changes once more (v3).
- Risk: boundary rules (which properties cross) are a compatibility surface; they follow the web's
  shadow-boundary behavior so that authors can reason about them.

## Alternatives considered

- **Keep `@import` as a separate run-time sheet**: a run-time load and a second ordering rule for no
  gain in the compiled tier; rejected by the owner.
- **Merge every unit's CSS into the global sheet**: a full re-prepare and restyle on every load and
  unload, and no isolation; rejected by the owner.
- **Implicit `@scope` only for untrusted units**: keeps units from styling out, but global rules
  still reach in; rejected by the owner in favour of a boundary.
- **Keep ADR-085's storage deferral**: about 2% of frame time was the only measured gain, but typed
  values are what makes prepare-time validation, run-time CSS and a typed designer output one path;
  rejected by the owner.

## Follow-up

- Issues: #1804 `@import` (section 1), #1805 attached sheets (section 2), #1806 isolation boundary
  (section 3), #1807 typed values, ADR-085 slices 2 to 7 (section 5); run-time loading and caching
  for units stays in #1799 (section 4).
- `stylesheet-v1.md` section 10 (`@import`, `@scope` forms, `:host`, `::slotted`) and section 7.2
  (attached-sheet and proximity keys); `compiled-stylesheet-v1.md` sections 5 and 10; ADR-048 and
  ADR-085 status lines point here.
