# ADR-088: Style resolved at build time for statically known structure

- Status: Proposed
- Date: 2026-12-02
- Area: styling
- Issues: #711, #735, #1281, #1285
- Amends: ADR-016, ADR-048
- Evidence: Proposed, gated on measurement; slice 1 is the analysis tool, slice 2 is not built (see the ADR implementation notes and [performance.md](../docs/design/performance.md)).
- Related: [ADR-085](ADR-085-typed-style-values.md) (the baked data is typed),
  [ADR-086](ADR-086-symbols-not-strings.md) (the analysis runs over symbols),
  [ADR-089](ADR-089-structure-journal.md), [ADR-087](ADR-087-dormant-subtrees-and-windowing.md),
  [ADR-040](ADR-040-generated-base-and-developer-class.md), [ADR-063](ADR-063-browser-matching-user-agent-defaults.md),
  issues #711, #735, #1285,
  [performance-findings.md](../docs/design/performance-findings.md) section 3.4g,
  [compiled-stylesheet-v1.md](../docs/specs/compiled-stylesheet-v1.md), PR #1281 (`samples/guibench`).
- Terms: a **template** is the element tree a component's TSX describes: its tags, static class
  names, static attributes and the position of every element in it. A **style id** (`StyleId`,
  `uint32`) names an immutable computed style. A **variant** is one computed style of an element for
  one combination of the dynamic inputs it depends on. The **environment** is the inputs the cascade
  reads that the template does not fix: colour scheme, theme tokens, viewport and container size,
  reduced motion, locale direction.
- History: **Proposed**, gated on measurement (see [Measurement gate](#measurement-gate)). Nothing here is implemented; the owner decides after the numbers are in.

## Context

### What a restyle does at run time

For each node that needs a style the engine matches the stylesheet's selectors against the node and
its ancestors (`SelectorIndex::match`, `matches_compound`), cascades the matched declarations
(`CascadeDeclaration`, a map), merges them over the parent's style, and interns the result
(`StyleInterner`). Two runtime shortcuts already exist because the work repeats:

- `MatchedStyleMemo` remembers the computed style for a *(parent style, matched rule list)* pair, so
  thousands of siblings of one class skip the cascade and the merge
  ([performance-findings.md](../docs/design/performance-findings.md) section 3.4g);
- `StyleInterner` makes equal styles share storage, so the memo's key is cheap.

The memo needs the matched rule list, so **matching still runs for every node**. In the flat WPR
profile of `samples/guibench` at 3,000 rows ([ADR-089](ADR-089-structure-journal.md)),
`SelectorIndex::match` is 1.6% of self time, `MatchedStyleMemo::find` 1.0%, the interaction and
animation style syncs about 3.4% (and their share of the 12% in the heap), `DiffingStyleProvider::resolve`
2.1% and `layout_digest` 1.8%, besides the lookups [ADR-085](ADR-085-typed-style-values.md) targets. This
is a flat profile with no call graph; the numbers say where time sits, not which caller owns it.

### What is known when the code is generated

Production has no JS or React runtime. `tessera_codegen` reads every TSX file of the project and every
stylesheet and component package it imports. For a component it knows:

- the template: which elements exist, their tags, their static `className` literals, their static
  attributes and their parents inside the component, as the IR ([ir-v1.md](../docs/specs/ir-v1.md));
- every selector of every embedded sheet, already parsed ([ADR-048](ADR-048-precompiled-embedded-stylesheets.md));
- which parts of an element are dynamic: a class built from state, an interpolated `style`, a
  conditional child.

So for the static part of a template, "which rules match this element" is a question about the
program, not about the data. The runtime answers it again for every instance, every restyle.

### Where the pseudo-states and the environment come in

The interaction states are a small closed set: `PseudoState` has eight bits (hover, active, focus,
focus-visible, disabled, checked, required, focus-within). The environment changes rarely (a theme switch, a
breakpoint, a resize across a container threshold). Neither is per-frame input.

## Decision

Resolve at generation time everything the template fixes; leave the rest as a small, finite
lookup.

### 1. Classify every rule against every element

For each element of each template, and each rule of the sheets that can reach it, the generator
decides one of:

| Class | Meaning | Resolved |
|---|---|---|
| static-true | the selector matches whatever the dynamic inputs are | at build time, into the element's base style |
| static-false | it cannot match | dropped |
| state | it matches only in some pseudo-states (`:hover`, `:focus-visible`, `:disabled`, ...) | a variant per reachable combination of the bits it reads |
| env | it is under `@media`, `@container`, `@supports` or reads a theme token or colour scheme | a variant per environment id the sheet distinguishes |
| context | it depends on an ancestor outside the component (a `.dark .card` from the app root) | resolved at mount (section 3) |
| dynamic | it reads something the generator cannot enumerate: a sibling position, `:has()`, a dynamic class | the run-time engine |

`subtree_local()` already records that a sheet has no sibling, `:has()` or structural selector; those
are the `dynamic` class and decide which sheets are fully eligible.

### 2. Bake style ids

For each element the generator computes the cascade over its static and state/env variants and
writes the results as **typed**, immutable, deduplicated styles ([ADR-085](ADR-085-typed-style-values.md))
in a generated table: constant data in the binary, no allocation at start-up. Inheritance is part of
the key: a child's computed style depends on its parent's, so the table is keyed by
*(element variant, parent style id)* and the generator walks the template top-down, which is exactly
the key `MatchedStyleMemo` uses at run time. Within a static template the whole chain is baked.

A node then carries a `StyleId`. The generated code writes it where today it writes
`set_class_name(...)` and the inline style, and the node's state change is a lookup:

```cpp
node->set_style(gen::style::card_base);                    // a constant
// a pseudo-state change: next = table[node.style_id][state_bits]  (no matching, no cascade)
```

A change of an interaction state is `variant_of(style_id, state)`, an indexed read in a table whose
rows are the (few) states the element's rules read. A theme or breakpoint change is a new environment
id, which selects a different row for every node by the same lookup.

### 3. Mount-time resolution for context-dependent rules

A reusable component (a library `Button`, a list row) can sit under ancestors the generator cannot
enumerate. The context rules it is subject to are resolved **once per instance, at mount**, into a
small context bitset, and the style id is `table[template, context_bits, ...]`. The result is cached
on the instance, so the cost is per mounted instance and not per frame, and a list of 3,000 rows
resolves its context once for the item template, not 3,000 times.

### 4. Shared by instances; dynamic classes are variants

All rows of a list use the item template's style ids. A dynamic class (`row.selected ? "on" : ""`)
contributes a bit to the variant index when the set of possible values is closed (a boolean, an enum,
a ternary of literals), and falls to the run-time engine when it is an arbitrary string.

### 5. The dynamic engine stays

The run-time cascade, matcher and memo remain, for: the `dynamic` class of rule, an arbitrary-string
class or inline style, stylesheets loaded at run time (a user theme asset, Studio's live reload, tests),
and design time. A node records which source its style came from (`Static` or `Dynamic`) in the bits it
already has, and the two paths produce the **same** `ComputedStyle` for the same input, which is a
gate item. The designer's preview and `style.info` use the dynamic engine and so cannot drift from
production silently.

### 6. Consequences for the frame

For a node with a static style id the restyle is an integer, the diff against the previous style is
an integer comparison (equal ids mean no change, so `DiffingStyleProvider` skips the node and the
transition bridge has nothing to start), and the layout digest of a style is computed once at build.

## Alternatives considered

1. **A better run-time style-sharing cache (Servo and Blink style).** Match once per distinct
   *(parent, classes, state)* and share. This is what `MatchedStyleMemo` does for the cascade and merge;
   extending it to skip matching is the smallest change and needs no generator work. It still pays a
   per-node lookup to find the key, keeps selectors and strings in the production binary, and cannot
   enumerate pseudo-state or theme variants ahead of the event. Worth doing as slice 0 if the rest is
   delayed; it is not the end state.
2. **Atomic classes (Tailwind style): one class is one declaration.** The cascade disappears because
   authors compose single-property classes. It removes the problem by changing how authors write CSS
   and gives up descendant and state selectors the framework already supports (browser-matching CSS,
   [ADR-063](ADR-063-browser-matching-user-agent-defaults.md)). Rejected.
3. **No cascade at all (Flutter style): styles are values passed in code.** Fastest, and abandons the
   CSS compatibility that is the premise of the project. Rejected.
4. **Bake the whole app's computed styles as one table, with no run-time engine.** Simpler runtime,
   but unusable for run-time themes, live reload, Studio, tests of arbitrary sheets, and arbitrary
   string classes. The fallback is not optional.

## Consequences

- Startup and steady frames do no selector matching, no cascade and no property-name lookup for
  statically resolved nodes. A 3,000-row list resolves its style once per template, not once per row.
- The binary gains a baked style table. It is deduplicated (an application has a few hundred distinct
  computed styles, not tens of thousands) and typed (8 bytes an entry, [ADR-085](ADR-085-typed-style-values.md)),
  so on the order of tens of kilobytes; this is an estimate to be measured, with a budget gate.
- A second implementation of the cascade now exists (the generator's) beside the engine's. The risk
  is divergence, so the generator **calls the engine's own cascade code** (the engine is already
  linked into `tessera_codegen` for `prepare`), and equivalence is tested, not assumed.
- Generation time grows with the number of elements times rules. The analysis is per template and
  per sheet and is cached by content hash.
- A change to a stylesheet or a component's template regenerates the baked table; the generated
  base ([ADR-040](ADR-040-generated-base-and-developer-class.md)) already regenerates wholesale.
- The structural-change work of [ADR-089](ADR-089-structure-journal.md) gets simpler for static
  subtrees: an inserted node with a baked style id needs no restyle, so the style tree has nothing to
  patch for it.

## Measurement gate

Accept only when all of these hold; repeat on Linux GCC before the ADR is accepted.

1. **Equivalence.** For a generated corpus of templates, sheets (with state, `@media`, `@container`,
   theme tokens, `@layer`, `::part`, inheritance) and environments, the baked style of every
   element equals what the dynamic engine computes for it, byte for byte, in every state and
   environment.
2. **No matching in the steady frame.** A counter of selector matches reads 0 for statically resolved
   nodes across a hover, a theme switch, a breakpoint change and a structural change in
   `samples/guibench` and the notes sample; matching reads non-zero only for `dynamic` rules.
3. **Profile.** `SelectorIndex::match`, `MatchedStyleMemo::find`, the style syncs and
   `DiffingStyleProvider::resolve` fall out of the top of the WPR/`perf` profile at 3,000 rows;
   absolute frame time is reported, not claimed. Start-up time of the sample is reported before and
   after.
4. **Pixels.** All lavapipe goldens are byte-identical; so is the designer preview of the same
   project, which runs the dynamic engine.
5. **Size.** The baked table is within a recorded budget (`check_memory_budget.py`, and the binary
   size gate) for the samples.
6. **Coverage report.** `tessera_codegen` reports, per project, how many elements were resolved
   statically and why the rest were not (`dynamic`, `context`), so authors can see and fix the
   cases that fall back.

## Migration slices

| # | Slice | Depends on | Risk |
|---|---|---|---|
| 0 | Counters for selector matches and memo hits; `MatchedStyleMemo` extended to skip matching where the key is already known (the fallback improvement) | none | low |
| 1 | The classification pass in the generator over the IR and the parsed sheets; the coverage report (no behavior change) | [ADR-085](ADR-085-typed-style-values.md) slice 3 | medium |
| 2 | Baked style table for static-true rules; `StyleId` on the node; `Static`/`Dynamic` source bit; equivalence corpus | 1 | high |
| 3 | State variants (pseudo-state tables) and the diff-by-id | 2 | high |
| 4 | Environment variants (theme, scheme, breakpoints) | 2 | medium |
| 5 | Mount-time context resolution and instance cache | 2 | high |
| 6 | Closed dynamic classes as variant bits | 2 | medium |
| 7 | Remove the redundant run-time work for `Static` nodes (`DiffingStyleProvider`, layout digest) | 3 | low |

## Slice 0 measurement (2026-12-04, Linux GCC, lavapipe, `samples/guibench --rows 3000`)

Counters `style_match_runs` and `style_memo_hit` now exist (per restyle pass, no atomic on the hot path).
Per iteration: filter 284 matches and 284 memo hits, page switch 290 and 290, hover-class scenarios 7 to 76 and
every one a hit, idle 0. So **the memo already hits on essentially every node** and matching runs only for the
few hundred nodes a change restyles (windowing, ADR-087, cut that from 12,000).

A `perf record` of the UI thread alone (process pinned to one core, filter scenario, 8 s, flat): none of
`SelectorIndex::match`, `MatchedStyleMemo::find` or the cascade is in the top 45 symbols (each under 0.5%;
`SceneStyleTree::resolve` and `compute` 0.7% each). What is there is the string-keyed property access that
[ADR-085](ADR-085-typed-style-values.md) targets: `lower_bound_in` over the computed-style entries 4.7%,
`StyleDefaults::id` 2.0%, `find_normalized` 1.4%, `StyleDefaults::find` 0.8%, `parse_background_layers`
2.9%, `parse_box_shadows` 1.0%, `parse_color` 0.5%, with `memcmp` 3.3%.

**Reading.** The slice 0 extension (skip the match when the key is known) would remove a cost that is under 1% of
the UI thread, so it is **not built**. The evidence points at the typed values of ADR-085, not at build-time
selector resolution, for the next step. Limits: one scenario profiled (filter, after a 4 s warm-up), no hover or
theme profile, and the premise of this ADR may still hold for larger sheets or deeper selectors than guibench's.

## Slice 1: the classification pass (2026-12-04)

`tessera_codegen --style-coverage FILE [--coverage-css CSS]... FILE.tsx...` writes a report and no C++
(`tools/codegen/style_coverage.{hpp,cpp}`, tested by `style_coverage_tests`). For every element of every
component template and every style rule it decides one of the six classes of section 1: static-true,
static-false, state (`:hover`, `:focus`, ...), env (`@media`, `@container`), context (an ancestor outside the
component, `@scope`, `::part`) or dynamic (a dynamic `className`, an attribute or id selector, a sibling
combinator, `:nth-child`, `:has`, a pseudo-element). An element is *resolvable* when it has a literal class set,
no dynamic inline style and no context or dynamic pair. Nothing in the generated code follows the report.

**`samples/guibench`** (its three sheets passed with `--coverage-css`, because the app loads them at run time
from `main.cpp` and the build therefore does not see them): 147 template elements and 143 rules give 106
static-true, 4 state, 0 env, 0 context and 2,135 dynamic pairs (all from the 15 elements with a dynamic
`className`), and the rest static-false. **117 of 147 elements (80%) are resolvable at build time**; the 30 that
are not are 15 dynamic classes and 4 dynamic inline styles (some overlap).

**What this does and does not say.** It says how much of a template the build can decide, which is the
precondition of sections 2 to 4, and that for guibench the answer is most of it. It does not say it is worth
doing: slice 0 measured matching under 1% of the UI thread, and the 147 elements stand in for about 48,000
nodes through the list templates. Two things it shows that the ADR assumed: the sheets are not known to the
build for an app that loads them at run time (the open question "whole-program analysis" is not
hypothetical), and the library components (`Button`, `Switch`) and the user-agent sheet are not in the
numbers. Not run on `samples/notes` (its package roots need the build's `--package` options).

## Slice 2: what blocks the baked table (2026-12-04)

Before writing code the slice was checked against the host, and it does not fit as written. Findings:

1. **The combined sheet does not exist at build time.** `AppHost::Impl::rebuild_cascade` (`src/app/host.cpp`)
   builds the cascade at run time, once per cascade generation, from the constructor sheet, the user-agent
   sheet, the sheets registered with `register_embedded_stylesheets` and the active theme asset, evaluated
   against the current `MediaContext`. Rule indices (what a baked matched list would hold) and the `@layer`
   and source order change with every generation, and a theme asset or a user sheet can arrive after the build.
2. **Inheritance makes the whole style depend on an unknown parent.** A component root sits under an ancestor the
   generator cannot see, so only the cascade winners (the declared part) can be baked. The merge with the
   inherited values is exactly what `MatchedStyleMemo` already caches by (parent style, matched list).
3. **Nothing is left to save.** Given 1 and 2 the baked part replaces the selector match and the cascade-table
   build, which slice 0 measured at under 1% of the UI thread (the memo hits on every node).

So a baked table would need either a closed world (the generator reproducing the host's sheet composition,
including the theme and the app's `main.cpp`, which `samples/guibench` shows it cannot) or a run-time check that
the sheets still equal the ones baked (a fingerprint that any run-time sheet breaks) for a gain below 1%.
Slice 2 is **not built**; the coverage report of slice 1 stays as the tool that tells an author what is static.

If the owner still wants it, the variant that does fit the host is a **run-time, template-keyed matched list**:
match once per template element per cascade generation and reuse it for every instance (3,000 rows, one match),
with a verify mode that compares it with a full match and counts mismatches. Its ceiling is the same under-1%,
so it is listed here and not started.

## Open questions for the owner

- **Eligibility.** Is whole-program analysis acceptable (the generator needs every TSX file and every
  sheet of the project, as it already reads them for the blob), or must a component library compile
  separately and resolve at mount?
- **Library components.** Are the bundled components (`packages/tessera-ui`) resolved with the
  application's sheets (best result, one table per app) or shipped with a table of their own?
- **Variant explosion.** A cap on the number of variants per element (for example 64) with a fall back
  to the dynamic engine above it, or no cap?
- **Binary size budget.** What is acceptable for the baked table, per application and for the
  Wasm/web target where size is a budget item?
- **Order.** Land this before [ADR-087](ADR-087-dormant-subtrees-and-windowing.md) or after? They are
  independent; this one needs [ADR-085](ADR-085-typed-style-values.md)'s typed values, and
  [ADR-087](ADR-087-dormant-subtrees-and-windowing.md) does not.
