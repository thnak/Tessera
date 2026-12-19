# ADR-113: Dynamic style values through CSS custom properties, and the sx classifier

- Status: Implemented
- Date: 2026-12-08
- Area: styling
- Issues: #1375, #1534
- Evidence: [custom_property_typed.cpp](../src/ui/style/var/custom_property_typed.cpp) and the `sx-classify` tool implement dynamic style values through custom properties.
- Related: [#1534](https://github.com/thnak/Tessera/issues/1534), [#1375](https://github.com/thnak/Tessera/issues/1375) (the quoted `--custom` key in `style`), [ADR-016](ADR-016-stylesheet-engine.md) (stylesheet engine), [ADR-056](ADR-056-update-dependency-masks-and-scheduled-children.md) (generated dirty masks), [ADR-085](ADR-085-typed-style-values.md) (typed style values), [ADR-064](ADR-064-astryx-style-component-system.md) (component system and theme tokens), [subset spec](../docs/specs/jsx-subset-v1-jsx.md) section 10.3, [stylesheet spec](../docs/specs/stylesheet-v1.md) sections 9 and 13.1, [sx to stylesheet guide](../docs/guides/sx-to-stylesheet.md)
- History: **Accepted** (the custom-property path is implemented end to end; the `sx` classifier ships as `tessera sx-classify`; the items under Follow-up are specified, not built)

## Context

A port assessment of a large React admin app found that its styling is mostly `sx` (MUI) and emotion
objects, and that a minority of those values depend on state or props (a progress width, a computed
colour, a per-row offset). `style={{ width }}` already works for a table property: the key is static
and the value is a pure expression. What a port cannot express is the pattern those apps rely on
for the rest: **one dynamic value read by several rules** (a base rule, a `:hover` rule, a media
rule, a descendant), because the key of the `style` object must be known at compile time
(`TESSERA_JSX_SUBSET_STYLE_DYNAMIC`) and a stylesheet rule cannot read a JavaScript variable.

Reading the code first, most of the mechanism already exists:

| Piece | State before this ADR |
|---|---|
| Front end: quoted `"--x"` key in `style`, value a string or a pure expression | landed (#1375), `jsx_rules_tests`, `lowering_style_keys_tests` |
| Engine: `var(--x, fallback)` at computed-value time, inheritance, cycle handling | landed (`var_resolve.cpp`, `style_var_tests`) |
| Codegen: a non-literal style value is applied by `apply_state()` through `set_inline_style`, gated by the binding's dirty mask | landed (`emit_dirty.cpp`, `interpolation.cpp`) |
| Scene write: `set_inline_style` marks `Dirty::Style` only when the stored value changed | landed (`node_metadata.cpp`) |
| Generated member names for two custom properties that differ by `-` vs `_` | **bug**: both folded to one member, a duplicate declaration in the output |
| Contract and behaviour tests for the dynamic path | missing |
| A way to turn an `sx` object into a class plus custom properties | missing |

## Decision

1. **The contract.** State and prop values reach a stylesheet only through custom properties. A
   component writes `style={{ "--w": width }}`; a rule reads it with `width: var(--w)` (with a
   fallback when the property can be unset). Keys stay static: `STYLE_DYNAMIC` is unchanged and a
   spread or computed key in `style` remains an error. The custom property is the *only* way to
   share one dynamic value among several rules, and it inherits, so a parent can feed a whole
   subtree.
2. **Value text.** A number is written bare (`{"--w": 120}` is `120`), and a length property that
   consumes it reads a bare number as px, the V1 length rule. A string is written verbatim. No
   spacing scale is applied: MUI's `p: 2` meaning 16px is a classifier rule, not a runtime rule.
3. **Dirty semantics.** The generated update path calls `set_inline_style` only for a binding whose
   dependency mask intersects the dirty cells, and the write marks `Dirty::Style` only when the
   stored text differs. A frame with no change therefore does no style work and presents nothing.
   After a real change the style stage recomputes the node and its descendants (custom properties
   inherit) and the frame's style diff decides the rest: a changed layout-group property marks
   layout, anything else marks paint, and an unresolvable difference repaints conservatively
   ([stylesheet-v1](../docs/specs/stylesheet-v1.md) 13.1). The custom property does not add a
   domain; it rides the existing style domain.
4. **Generated member names are injective.** A custom property name becomes a C++ identifier
   fragment with `-` as `_d`, `_` as `_u` and any other byte as `_xHH`, in both the metadata member
   and the dirty-mask constant, so `--pad-x` and `--pad_x` on one node generate two members.
   Non-custom style names keep the old fold, so existing generated output is byte-identical.
5. **`tessera sx-classify`.** A command that reads the object literal of an `sx` prop (or
   `(theme) => ({...})`) and prints a stylesheet class, the `style` attribute carrying its dynamic
   values as custom properties, and the theme tokens the stylesheet reads. It classifies each entry:
   a literal is a declaration; a palette path (`'primary.main'`, `theme.palette.text.secondary`)
   becomes `var(--color-primary-main)`; `theme.spacing(n)` and `p: 2` become `n * 8px`;
   `alpha(theme.palette.x.y, a)` becomes `color-mix(in srgb, var(--color-x-y) a%, transparent)`;
   a state or prop expression becomes `--sx-<property>` plus `prop: var(--sx-<property>)`;
   `{ xs, sm, md, lg, xl }` becomes the base rule plus `@media (min-width: ...)` rules; `&:hover`
   and `& .child` keys become selectors; an `@media` key is kept. Spreads, computed keys and
   callbacks it cannot map are listed as manual work with a comment in the output, never dropped.
   It is a text-level classifier (it reads no JavaScript semantics), so it is a first pass for a
   port author, not a build step.
6. **Palette to token mapping.** The mapping is mechanical: `<group>.<shade>[.<variant>]` becomes
   `--color-<group>-<shade>[-<variant>]` in kebab case (`text.secondary` is `--color-text-secondary`,
   `primary.contrastText` is `--color-primary-contrast-text`, `divider` is `--color-divider`), and
   `theme.shape.borderRadius` is `--shape-border-radius`. The project's theme must define the names
   the classifier lists ([theme source](../docs/specs/theme-source-v1.md)); the guide has the table.

## Consequences

- No new diagnostic code and no IR change: the feature is a documented use of existing parts plus
  the injective naming fix and the classifier.
- A dynamic value on a spacing or sizing property needs the final length: a classifier output for
  `width: pct` reports it for review, because MUI would have read a number at most 1 as a fraction.
- The dirty path is bounded by the existing limits: 16 inline declarations per node, and a
  value or name length cap in the scene's inline style table.

## Alternatives

- **Allow computed keys in `style`.** Rejected: the set of properties must be known at compile
  time for validation, dirty masks and the generated member names.
- **A runtime `sx` prop with theme callbacks.** Rejected: it needs a JS-like evaluator in
  production, which ADR-036 rules out, and it hides the style cost the stylesheet engine makes
  precompilable (ADR-048, ADR-088).
- **Typed custom properties (`@property`) for unit handling.** Deferred: parsed today, untyped in
  V1 ([stylesheet-v1](../docs/specs/stylesheet-v1.md) section 9).

## Follow-up

- ~~A project-wide mode~~ done: `tessera sx-classify --project <dir>` ([guide](../docs/guides/sx-to-stylesheet.md) section 4).
- ~~A `TESSERA_JSX_SUBSET_STYLE_DYNAMIC` help line that names this pattern~~ done (the fix-it of the diagnostic).
- ~~A frame-level test that drives a state change through a real `FramePipeline` and asserts the
  layout/paint split for a custom property that feeds `width` versus `color`.~~ done:
  `app_host_custom_property` runs the production `AppHost` frame (style, layout, sync, damage, paint). Writing
  it found the defect below.

## Amendment: a rule reads the node's own inline custom property

The contract (decision 1) is that a rule reads what the component writes: `style={{ "--w": w }}` with
`.bar { width: var(--w) }` on the **same element**, which is also the shape the classifier emits
(`--sx-<property>` on the element, the `var()` in its class). That did not work. `var()` is resolved inside
the cascade (`compute_style`), and the node's inline declarations were applied afterwards
(`apply_inline_declarations`), so the rule had already taken its fallback, or the value inherited from an
ancestor; an inline `--w` reached only descendants and the node's own inline `var()` declarations. The
earlier tests covered those two paths and the generated code, never a stylesheet rule on the same node.

The fix: `SceneStyleTree` hands the node's inline **custom** properties (names starting `--`) to
`CompiledStyleSheet::compute`, which adds them to the cascade table as inline-origin declarations before
`var()` resolves. A node with none takes the unchanged memoised path with no allocation; a node with some
is computed without the memo (its key is the matched rules and the parent only), so its cost is one cascade
per restyle of that node. Ordinary inline declarations keep their later pass. Tests: `style_var`
(own value over an inherited one, two rules sharing it, a custom property that uses `var()`, the walked and
the memoised path, removal and fallback) and `app_host_custom_property`.

## Owner decision: palette token names (resolved)

The first classifier emitted `--color-primary-main` and `--shape-border-radius`. Checked against the bundled themes
(ADR-064 naming: `--accent`, `--on-surface-muted`, `--danger`, `--surface-raised`, `--border`, `--radius-md`), they
differ, so the classifier now maps the palette paths the themes define to those tokens
([guide](../docs/guides/sx-to-stylesheet.md) section 3). A path with no bundled token (`secondary.*`, `info.*`, `grey.*`)
keeps the mechanical `--color-<group>-<shade>` name and is reported as "define in the project theme". Choice made by the
implementer for the owner to confirm: no new bundled tokens were added for those groups.
