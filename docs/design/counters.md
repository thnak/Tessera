# CSS counters, `content` and `::marker`

Design note for `counter-reset`, `counter-increment`, `counter-set`, the `counter()`/`counters()`
functions of `content`, the `::marker` pseudo-element and `display: list-item` (issue #1005).
Normative property rows: [`stylesheet-property-status-v1.md`](../specs/stylesheet-property-status-v1.md).
List markers themselves stay described in [`list-style.md`](list-style.md).

## 1. Scope of the slice

Implemented:

- the three counter longhands, with the CSS Lists 3 scope rules;
- `content` on `::marker`, resolving quoted strings and `counter()`/`counters()` with the built-in
  counter styles;
- a `::marker` style slot for an **outside** marker (colour, font, `content`); no rule keeps the
  pre-#1005 rendering;
- `display: list-item` as a block-flow box that generates an outside marker.

Deferred, explicitly:

- **`@counter-style`**. The parser and the counter formatter only know the built-in styles of
  [`list_style.hpp`](../../include/tessera/ui/style/text/list_style.hpp) (`decimal`, the alphabetic and
  roman pairs). A custom style name falls back to `decimal` in `counter()` and is rejected by
  `list-style-type` with a diagnostic. This is a self-contained follow-up: a `@counter-style` rule
  table, a `symbols`-based formatter and a name lookup in `counter_text`.
- **`::before`/`::after` generated boxes.** They are still parse-only; `content` is painted only
  for `::marker`. An ordinary element's `content` is validated, computed and never painted.
- **`::marker` on an inside marker.** The inside marker is the first-line box of the item's first
  `Text`; that path keeps the element style (see `list-style-inside.md`).
- **`attr()`, `url()`, the quote keywords** in `content`; the declaration is rejected with a
  diagnostic.

## 2. Where counters live

The cascade is per node and bottom-up-ish: `SceneStyleTree::resolve_slot` computes a node from its
parent's memoised style and knows nothing about siblings, so a counter value (which depends on
document order) cannot live in an interned `ComputedStyle`. Paint is the other tempting place, but
a counter must not be re-walked per frame.

The seam is therefore the style generation:

1. `CompiledStyleSheet` records `has_counter_features()` while compiling: any rule declaring
   `counter-reset`, `counter-set`, `counter-increment` or `content`. A sheet without one pays
   nothing.
2. The first `::marker` content query after a restyle calls
   `SceneStyleTree::build_counter_cache` (`src/ui/style/stylesheet/scene_style_counters.cpp`). It walks the
   captured slot tree in document order, resolves each node's memoised style, applies that node's
   counter properties to a `CounterScope`, and caches a **copy of the in-scope stack** per slot.
3. `resolve_marker_content` wraps that copy in a `SnapshotLookup` and substitutes the `content`
   text. Paint calls it through `StyleProvider::marker_content`; the default provider answer is
   nullopt, which keeps a test stub and an animation overlay on the old marker rendering.

The cache is invalidated by `begin_memo`, `restyle_subtree`, `restyle_node`, `set_container_source`
and `reconcile`; it is rebuilt lazily, never on a clean frame. The cost is one style resolve per
node for a sheet that uses counters, bounded by the same depth budget as every other style walk.

## 3. Counter semantics

`CounterScope` (`include/tessera/ui/style/text/counters.hpp`) is a stack of
`{name, value, scope_depth}`. On entering an element at depth `d` the properties apply in this
order, matching CSS Lists 3:

1. `counter-reset` pushes a new instance (default 0) — a same-named instance from an ancestor is
   shadowed, which is what makes `counters()` show a path.
2. `counter-set` writes the nearest instance, creating one at `d` when none is in scope.
3. `counter-increment` adds to the nearest instance (default 1), creating one at `d` when none is in
   scope.

On leaving the element, instances created by its **descendants** (`scope_depth > d`) are popped. An
instance created at `d` stays alive for the following siblings at depth `d`, because CSS gives a
counter the scope of its element, its descendants **and its following siblings**. That is why the
classic `body { counter-reset: section } h1 { counter-increment: section }` numbers every heading
even though only `body` resets.

A consequence worth stating: a reset on one sibling is in scope for the next sibling, so the next
sibling's increment updates the shadowing instance, not the outer one. This matches the CSS scope
definition; the test `test_nested_shadowing` pins it.

`counter()` reads the innermost instance and reports `0` when no counter of that name is in scope
(CSS's fallback). `counters(name, separator)` joins every in-scope instance of the name, outermost
first, with the separator. Both take an optional built-in counter style; an invalid value falls
back to `decimal`. Number spelling is shared with list markers through
`format_counter_number` (`list_style.cpp`), so roman/alphabetic fallbacks cannot drift between the
two consumers.

## 4. `content` grammar and `::marker`

`content` accepts `normal`, `none`, and a sequence of quoted strings, `counter(name[, style])` and
`counters(name, separator[, style])`. `is_supported_content` is the registry validator; the same
parser (`counters.cpp`) resolves the text, so a value the sheet accepted is one paint can draw.
`normal` is not an override (the marker falls back to `list-style-type`), `none` draws no marker,
and an empty result after substitution also draws nothing.

Paint (`paint_list_marker.cpp`) resolves the marker's style through
`StyleProvider::compute_pseudo_element(node, "marker", element_style)`. When a `::marker` rule
matches, it supplies `color`, the font properties and `content`; `list-style-*` are inherited, so
they still come from the item. When no rule matches, the item's own style is used exactly as before
— the no-counter, no-pseudo path is byte-identical to the previous behaviour.

`::marker` is added to the selector-support answer (`@supports selector(::marker)`), is the third
implemented pseudo-element after `::part()`/`::selection`, and is resolved per painted marker, not
cached in the style memo (the same choice `::selection` makes).

## 5. `display: list-item`

`display` is a block flow for `list-item` (`layout_style.cpp`): a column flex box with stretched
children, the same mapping as `block`. Paint generates a marker when the node has
`role="listitem"` **or** computes `display: list-item`; the ordinal still comes from the listitem
siblings of the parent. `@supports (display: list-item)` now answers true. The initial
`list-style-type` stays `none` (see `list-style.md`), so `display: list-item` alone draws nothing
until a type is set — a deliberate compat choice, not CSS's `disc` initial.

Limitations: the ordinal walk counts `role="listitem"` siblings, so a sibling that only carries
`display: list-item` is not counted; the paint-cache signature keeps the role-based ordinal. The
`display: list-item` marker is therefore intended for a single item or a role-tagged list whose
items carry the role too.

## 6. Tests

`tests/unit/counters_tests.cpp` (`counters`): value grammar, `counter()`/`counters()` and style
formatting, increment sequence, reset start and step, `counter-set`, nested shadowing and
following-sibling scope, and the no-counter regression. `tests/unit/list_style_tests.cpp`
(`list_style`) adds `::marker` colour/content and `display: list-item` paint cases; every existing
marker case stays unchanged, which is the no-regression gate.
