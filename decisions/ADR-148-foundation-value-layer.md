# ADR-148: A foundation value layer below the style engine

- Status: Implemented
- Date: 2026-12-19
- Area: styling
- Issues: none
- Evidence: [`tessera_value`](../src/foundation/value/CMakeLists.txt) is its own static library, [`check_foundation_layering.py`](../scripts/check_foundation_layering.py) enforces its dependencies, and [`value_codec_tests.cpp`](../tests/unit/value_codec_tests.cpp) links it alone.
- Related: [ADR-085](ADR-085-typed-style-values.md) (typed style values), [ADR-086](ADR-086-symbols-not-strings.md) (symbols), [ADR-120](ADR-120-build-time-names-and-style-tables.md) (build-time names), [style-areas](../docs/architecture/style-areas.md), [foundation-value](../docs/architecture/foundation-value.md)

## Context

The style engine is thirteen area libraries (`docs/architecture/style-areas.md`). Every reader of a
computed style (layout, paint, text, accessibility, the frame, every scene test) linked the `values`
and `color` areas, because `ComputedStyle` and the paint pass called into them. `nm` showed the reason:
the readers called about 40 symbols outside `ComputedStyle`, but each of `computed_value.cpp`,
`color.cpp`, `gradient.cpp` and `background_layers.cpp` held one tiny accessor next to a large parser,
so the closure of the readers pulled every object of both areas. Editing a colour parser relinked 920
of 1807 executables, and the area split of the style engine cannot reduce that: the areas are
cycle-free precisely because the types are below the parsers, but the *libraries* were not split the
same way. The symbol table, the class-list table and the inline value tables lived in `tessera_scene`
only because the style libraries linked it.

## Decision

1. **A foundation layer**, `src/foundation/` and `include/tessera/foundation/`, holds the style value
   vocabulary and the functions a reader calls that need no parser. It is the static library
   `tessera_value`. It includes the standard library, its own headers and `tessera/detail/`, and links
   no other `tessera_*` target; `scripts/check_foundation_layering.py` is a release gate.
2. **Types and parsers are split by header.** A type header moves to the foundation; the parse and
   format declarations of a grammar become a `*_parse.hpp` header in the style `values` (or `color`)
   area. There are no forwarding headers: a file includes the foundation header for the type and the
   parse header only when it parses.
3. **Three new style areas keep the readers off the parsers**: `transform` (the text grammar and the
   Mat3 evaluation, which need `rendering/rhi` types the foundation may not include), `assign`
   (`ComputedStyle::set` from text and the `StyleDefaults` constructor, which parse), and the existing
   `values` and `color` areas stay the parsers. The `core` area is deleted.
4. **Boundary readers install their parsers.** Paint's raw-text fallback reads colour, aggregate and
   clip-path text through `value_codec.hpp` function-pointer slots that a linked parser fills in
   (static initializer, and `install_text_parsers()` from every typed-parse entry). An empty slot reads
   nothing, which is correct because a program without a parser has no text values.
5. **The scene-side libraries may not include or link the parsing or cascade areas**
   (`style-layering`), so an edit to a parser cannot reach them.
6. **The namespace stays `tessera::ui::style`.** The boundary is the folder, the library and the gate.
7. Clean break: files moved with `git mv`, every include and link line rewritten, no forwarding header
   and no compatibility shim.

## Consequences

- An edit to a colour or value parser relinks the executables that parse text (644 and 632 of 1807),
  not every program with a scene (920 and 908 before).
- An edit to the foundation relinks every program with a scene (about 1025). That is acceptable
  because the layer is small (16 objects) and meant to change rarely.
- A program that hands raw text to a paint reader without parsing anything must install the parsers
  itself (`install_text_parsers()`); the two clip-path tests do. A missed install is silent, so the
  rule is stated in `foundation-value.md` and covered by tests that fail when a parser is missing.
- `tessera_animation` still links the cascade through `properties`; splitting its style builders from
  its curves is the next lever (`tessera_easing` is the first piece).

## Alternatives considered

- **Keep the types in `values` and only reorder link lines.** Rejected: the closure is object-level
  and the readers need objects that also hold parsers; no link order separates them.
- **Move only the four mixed objects' accessors.** Rejected as the whole answer: the types they take
  live in headers that include the parse declarations, so the moved code would still sit above the
  grammar it serves.
- **Weak symbols for the parsers.** Rejected: a weak undefined reference does not pull an archive
  member, so the parser would silently not link.
- **Shared libraries.** Rejected: static linking of the program is a project constraint.
