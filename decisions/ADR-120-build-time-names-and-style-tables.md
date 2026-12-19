# ADR-120: Build-time names and constexpr style tables

- Status: Accepted
- Date: 2026-12-09
- Area: runtime
- Issues: none
- Evidence: Accepted (slices 1, 3 and 4a implemented; slice 2 and planned items not built): [emit_dirty.cpp](../src/compiler/codegen/src/reads/emit_dirty.cpp) and [typed_tables_internal.hpp](../src/ui/style/values/typed_tables_internal.hpp) hold the build-time names/style tables.
- Related: [ADR-016](ADR-016-stylesheet-engine.md) (stylesheet engine), [ADR-048](ADR-048-precompiled-embedded-stylesheets.md) (precompiled blob, now design-time only), [ADR-085](ADR-085-typed-style-values.md) (typed values), [ADR-086](ADR-086-symbols-not-strings.md) (symbols), [ADR-088](ADR-088-build-time-style-resolution.md) (build-time style resolution), [ADR-110](ADR-110-dom-browser-api-substitutes.md) (DOM substitutes), [compiled stylesheet spec](../docs/specs/compiled-stylesheet-v1.md) section 12, [DOM substitutes spec](../docs/specs/dom-substitutes-v1.md) section 3.1

The number is the next free one at the time of writing: ADR-114 to ADR-119 are claimed by merged or open pull requests. Renumber on rebase if another lands under 120.
- History: **Accepted** (slices 1, 3 and 4a implemented; slice 2 and the items under Planned are specified, not built)

## Context

A production app already knows every stylesheet, every class name and every animation name it will
use when it is built, and still pays for them at start-up and on every class change: the embedded blob
(ADR-048) is hashed, validated and copied into a `PreparedStyleSheet`; a generated
`set_class_name("a b")` interns the string and splits it every time it runs; a by-name animation
control compares strings; a CSS-in-the-DOM style lookup (`querySelector`) is rejected, so ports route
around it with dynamic code. The owner's direction (2026-12-09): production style data is **program
data**, read by the engine directly, and the byte blob is a design-time and hot-reload format.

## Decision

1. **Production style data is constexpr typed tables.** The CLI emits `<module>_style_tables.hpp`:
   flat range-indexed arrays of trivially copyable structs (`include/tessera/ui/style/stylesheet/static_stylesheet.hpp`)
   with symbols and typed values. `AppHost::register_static_stylesheets` materializes them into the
   same `PreparedStyleSheet` the blob loader produces, with no tokenizing, parsing, hashing or
   validation. The blob stays behind `tessera_codegen --embed-blobs` for the studio and hot reload.
   The dynamic cascade is unchanged and now sees only symbols, ids and typed values from this source.
   Details: compiled-stylesheet-v1 section 12.
2. **One static symbol table shared by tables and generated code.** A build-time name gets a
   *content-hash id* (31-bit FNV-1a, top bit set) instead of an index into a project-wide table. Two
   modules agree on the id of `"primary"` without sharing a counter, so the per-component headers the
   generator already emits stay independent (a project-wide names file would have changed the file
   set every codegen test pins). The engine's `symbols()` and `class_lists()` consult a fixed,
   allocation-free open-addressing registry of installed names before the dynamic table, so static
   ids are `find`-able with one probe and never reach the append-only dynamic table.
   - **Collisions are build errors**: two names of one module that hash alike are
     `TESSERA_CODEGEN_NAME_COLLISION`; a collision with another module, or with a name interned
     dynamically before install, makes the installer refuse and the generated installer abort at
     start-up (a programming error, found by the first test run).
   - **Static `className`** compiles to `set_class_name(kClassList<"a b">)`, a compile-time
     `ClassList` handle: no string, no split, no intern, no allocation (measured with a counting
     `operator new`).
   - **A closed dynamic class** (a ternary or template over literals, at most four choices) compiles to
     a choice among known handles, `cond ? kClassList<"x on"> : kClassList<"x">`, in `apply_state`.
     `clsx`/`cn` are not in the lowering today, so they are Planned.
   - The string overloads stay for text that is dynamic.
3. **StyleId per static node and a constexpr variant table (ADR-088).** *Planned, not built in this
   change.* The combined sheet is not known at build time (library sheets, theme, other add-ons), so the
   design is: the generator emits, per component, `(base StyleId, state bits -> StyleId)`; the table
   carries a fingerprint of the sheet set it was resolved against; the style pass honours a StyleId only
   while the active sheet set has that fingerprint and falls back to the dynamic engine otherwise (and
   for any input unknown at compile time). Exact next step: add `StyleId` to `NodeMetadata` beside the
   class handle, resolve `kClassList` handles against `kStaticStylesheets` in the CLI, and run the
   ADR-088 measurement gate on `samples/guibench` (style_match_runs, frame style ms, start-up and size) before
   defaulting it on.
4. **Animation controls take symbols; events are plain data.** `pause/resume/stop/restart/target_name_state`
   have `Symbol` overloads that carry the implementation; the `string_view` forms `find` the name and
   never intern (a name no animation uses cannot match). Events carry numeric ids and symbols
   (`name_symbol`, `PropertyId`, a view into the symbol table for the text). The queue never drops an
   end or cancel event: only `Iteration` events may be dropped, and the others grow the queue, counted
   in `grown_events`, so a stalled consumer cannot lose a completion.
5. **Literal DOM queries are resolved at compile time, in the component only.** `document.querySelector("<lit>")`,
   `document.getElementById("<lit>")` and `r.closest("<lit>")` become `useRef(null)` plus `ref={r}` on the first
   matching element of the JSX the component writes (dom-substitutes-v1 section 3.1). A selector that
   cannot be decided at build time (a dynamic `className`, no match, an unsupported form) is
   `TESSERA_JSX_SUBSET_DOM` with a hint naming the supported forms; a dynamic selector string stays
   rejected. `@scope` and `::part()` survive in compiled tables (the corpus test compares them with the
   parsed model). **Planned**: a precompiled selector that queries the subtree at run time and returns a
   bounded span without allocating, `querySelectorAll`, and `matches` as a build-time boolean; they need
   the scene to record component boundaries.

## Consequences

- Start-up no longer parses, hashes or validates style data and does not allocate for it; a static class
  change allocates nothing. Both are covered by deterministic tests (`static_names_allocation`,
  `static_stylesheet_tests`, `static_style_panel_tests`).
- The blob format is not removed, so hot reload and the studio are unaffected; both forms materialize
  into one model and a corpus test (about two dozen sheets covering `@scope`, `::part`, nested `:not`,
  layers, media and container queries, keyframes) requires byte-equal serialization.
- Generated headers grow (the tables are source); the text of each declaration is still stored because
  the cascade reads text until ADR-085's storage change.
- A static id is a hash, not a dense index: a dense index would make a table lookup a plain array read
  but couple modules. The registry costs one probe per `find`, which is not on a per-frame path.

## Alternatives considered

- **Project-wide dense symbol table**: smaller ids, but a new generated file that every codegen test
  and every incremental build would have to know about. Rejected for this slice; can be layered on later
  because ids are opaque.
- **Keep the blob as the production form and speed up the loader**: still hashes and copies at start-up.
- **Resolve queries at run time over the scene**: needs a component boundary in the scene and returns
  dynamic containers; kept as the Planned part of decision 5.

## Planned (next steps)

| Item | Exact next step |
|---|---|
| Decision 3, StyleId and variants | see decision 3 |
| `clsx`/`cn` closed classes | add the helper to the lowering, then extend `emit_static_names` |
| Run-time precompiled selector query | record component roots in the scene, add `query(selector, span<NodeRef>)` |
| Gallery on the embedded tables | switch `samples/gallery/resources.cpp` to `register_static_stylesheets` once the CLI is wired into its CMake target; kept on the blob path in this change |
