# ADR-086: Identifiers are symbols, not strings, in the production runtime

- Status: Accepted
- Date: 2026-12-02
- Area: runtime
- Issues: #701, #733, #735, #1346, #1873
- Amends: ADR-024, ADR-040
- Evidence: Accepted (owner, 2026-12-16; slices 86a-86f landed, ordered slices open in #1873): [element_kind.cpp](../src/ui/scene/element_kind.cpp), [aria_key.hpp](../include/tessera/ui/scene/aria_key.hpp) and [symbol_table_tests.cpp](../tests/unit/symbol_table_tests.cpp) cover the runtime symbols-not-strings state; the hot-path string allowlist is empty for paint, layout and frame.
- Related: [ADR-085](ADR-085-typed-style-values.md) (typed style values and property ids; the value
  half of this ADR), [ADR-089](ADR-089-structure-journal.md), issues #735, #733 (per-frame
  re-parse), #701, [compiled-stylesheet-v1.md](../docs/specs/compiled-stylesheet-v1.md),
  [scene-graph.md](../docs/design/scene-graph.md), [memory-model-v1.md](../docs/specs/memory-model-v1.md).
- Terms: a **symbol** is a small integer (`uint32`) that names an interned string. An **identifier**
  is a name the framework or the author chose: an element tag, an `id`, a class, a part, a component
  name, an `aria-*` attribute name, a property name, an event name, a custom property, an
  animation or keyframes name. **User text** is content a person reads or supplies: labels, messages,
  URLs, file paths, catalog strings, data from a service. The **boundary** is where a name enters the
  runtime: a stylesheet load, a generated call, a setter, a theme or catalog load.
- History: **Accepted** (owner, 2026-12-16; the measurement gate is waived, tracked in [#1346](https://github.com/thnak/Tessera/pull/1346), ordered slices in [#1873](https://github.com/thnak/Tessera/issues/1873)). Partly implemented: slices 86a-86f landed; see [Implementation state](#implementation-state). The former gate is kept as [regression checks](#regression-checks-gate-waived), not as a go/no-go.

## Context

Identifiers reach the per-frame passes as strings and are compared as strings.

| Where | What is a string today | Evidence |
|---|---|---|
| selector matching | `CompoundSelector{std::string tag; std::string id; std::vector<std::string> classes; ...}` compared with `!=` and `std::find` per node per rule | `include/tessera/ui/style/selector/selector.hpp`, `src/ui/style/selector/selector_match.cpp` (`matches_compound`, `has_class`); `SelectorIndex::match` 1.6% of self time |
| node metadata | `element_tag`, `element_id`, `class_name`, `part`, `component`, role and automation id as `string_view`; classes split to a three-slot `InlineList<string_view>` | `include/tessera/ui/scene/node_metadata.hpp`; `NodeMetadata::element_tag` 0.6% |
| aria | a bounded table of `{name, value}` views; `aria_hidden(node)` scans names, trims a value and parses it for every node on every a11y rebuild | `src/ui/accessibility/a11y_tree.cpp`; `aria_hidden` 1.3% |
| style | property and custom-property names (see [ADR-085](ADR-085-typed-style-values.md)) | about 20% of self time with the values |
| registries | `unordered_map<string, ...>` for named colours, and the registry's handler map | 0.5% in the profile; `color.cpp` |
| generated code | `set_element_tag("div")`, `set_class_name("card primary")`, `set_aria("aria-label", ...)`, `set_inline_style("width", "12px")` | `src/compiler/codegen/src/nodes/emit_node_attributes.cpp` |

The numbers are from the flat WPR profile of `samples/guibench` at 3,000 rows described in
[ADR-089](ADR-089-structure-journal.md): flat, no call graph, so the shares say where time sits, not
which caller owns it.

Two facts make this tractable:

- **The world is closed.** There is no JS or React runtime in production (CLAUDE.md, ADR-024). Every
  tag, class, id, part, component, `aria-*` name, property and event name written in TSX or CSS is
  known when `tessera_codegen` runs. Only names built from run-time data (a class chosen by a service
  value) are open.
- **Most of these are already enums where it mattered.** `EventType` is an enum; roles and states have
  enums in the a11y layer; the node's dirty and input-policy flags are bits. What is left is the
  open-ended vocabulary: tags, ids, classes, parts, custom properties, and the attribute names.

The recurring failure is the same one each time: a name is parsed or compared inside a pass that runs
for every node, because the boundary was not where the parse happens. #733 fixed per-frame CSS
re-parse once by hand; this ADR makes it a rule with a gate.

## Decision

At the boundary a name becomes a symbol or an enum, and nothing after the boundary compares,
hashes, parses or allocates a string for an identifier.

### 1. The symbol table

```cpp
enum class Symbol : std::uint32_t { None = 0 };

class SymbolTable {
public:
    [[nodiscard]] Symbol intern(std::string_view name);           // boundary only
    [[nodiscard]] Symbol find(std::string_view name) const;       // None when absent
    [[nodiscard]] std::string_view name(Symbol) const;            // empty when names are stripped
};
```

- **Built-in vocabulary** (HTML tags, `aria-*` names, event names, pseudo-class names, the keyword
  spellings the cascade must accept) are compile-time constants generated from one canonical list,
  `sym::div`, `sym::aria_hidden`. Their ids are fixed by the list and the list's version is part of
  the blob's engine schema.
- **Application vocabulary** (classes, ids, parts, component names, custom properties, keyframes and
  animation names) is assigned by the generator: it sees every TSX file and stylesheet of the closed
  project, sorts the names and emits a `symbols` table with constants (`gen::sym::card`). The embedded
  blobs carry a symbol section and are written against it, so a selector's class is an integer in the
  blob. A blob built against a different table is remapped once at load, in O(table).
- **Open names** (built from data at run time) are interned by the setter, on the UI thread, once per
  distinct string. The table is append-only. An async task that wants to set a class hands the string
  to the UI thread; it never interns from another thread.
- A property's id is the dense `PropertyId` of [ADR-085](ADR-085-typed-style-values.md), because it
  indexes arrays; it is derived from the same built-in list.

### 2. Metadata stores symbols

`NodeMetadata` stores `Symbol` for tag, id, component, part names and a small sorted array of class
symbols. `set_class_name(string_view)` splits and interns once. Generated code passes constants:

```cpp
node->set_tag(sym::div);
node->set_classes({gen::sym::card, gen::sym::primary});  // a constexpr array
```

Element kind and role are enums. The `kMaxMetadataBytes` caps stay for the strings that remain (labels),
and the node-size budget (`kNodeSizeBudget`) is re-measured: a symbol is 4 bytes where a view is 16.

### 3. Selectors match integers

`CompoundSelector` holds a tag symbol, an id symbol, class symbols and pseudo-class enums. A match is
integer compares over sorted small arrays. The engine may add the standard descendant-combinator
prefilter (a per-node and per-ancestor Bloom filter of class and id symbols) as a slice of its own
when the profile shows `SelectorIndex::match` still matters; it is not part of the decision.

### 4. Aria is typed where it is a flag or an enum

The known keys are an `AriaKey` enum. Boolean and enumerated states (`aria-hidden`,
`aria-expanded`, `aria-modal`, `aria-live`, `role`) are parsed when set and stored as bits or
enums on the node next to the existing input-policy bits, so a pass reads a bit. Free text
(`aria-label`, `aria-description`, `aria-href`) stays a view and is read, never parsed, in a frame
pass. This also removes the `is_true(trim(...))` per node in `aria_hidden`.

### 5. What stays a string

User text and everything the author did not choose as a name: labels, messages, catalog entries,
URLs, paths, service data, an `aria-label`'s content, an automation id (a test-facing contract; it is
compared by test code, not by a pass). These are never parsed or compared in a per-frame pass. If one
needs a lookup, the lookup is a hash built at load.

### 6. Production builds do not carry the names

A CMake option `TESSERA_RETAIN_NAMES` (ON in dev, design-time and Studio builds and in tests; OFF in a
production release):

- ON: the symbol table keeps its strings, `Symbol::name()` works, diagnostics read as they do today,
  and the blob keeps whatever the designer needs.
- OFF: the table keeps no name text. A symbol prints as `sym#1234`. The generator writes
  `symbols.map` next to the build so `tessera symbols` can turn an id in a crash dump or log back
  into a name. Selector text, class names and property names are not in the shipped binary.

The saving is secondary (it shrinks the binary and removes strings from the shipped artifact); the
reason for it is that code which cannot read a name cannot be tempted to compare one. A test lane
builds with the option OFF so a name read on a production path fails there.

### 7. Enforcement

A rule with no check is a convention that erodes (the #733 history). Three checks:

1. **A string-op counter in test builds.** `frame_alloc_probe` gains rows counting `intern`, `parse_*`
   and identifier-string constructions in the steady frame. The budget is 0 and ratchets in the way
   `tests/golden/perf/alloc_budget.json` does (`check_alloc_budget.py`): a row above budget fails, a
   row below warns.
2. **A source gate, `scripts/check_hot_path_strings.py`.** Over `src/ui/{paint,layout,frame,accessibility,scene}`
   it forbids the `parse_*` family, `std::string` construction from a view, and `==`/`find` against a string
   literal. An allowlist records what is not migrated yet and may only shrink, like the other ratchets
   in `scripts/gates.py`.
3. **The names-stripped lane** of section 6.

## Alternatives considered

1. **Intern to a canonical pointer and compare pointers.** Simpler: no ids and no generator tables.
   It keeps the characters resident, gives no dense index for arrays or sorted sets, cannot strip
   names from a production build, and a pointer is 8 bytes. Ids also make the blob smaller and the
   remap well defined. Rejected unless the generator table proves too costly to maintain.
2. **Keep strings and precompute a hash.** Cheaper than today and still a string to hold, compare on
   collision, and allocate when built. It does not give the "cannot read a name" property.
3. **A perfect hash for the built-in vocabulary only.** Fine for built-ins and subsumed by generated
   constants; it does nothing for classes and ids, which are the open vocabulary.
4. **Do nothing and fix call sites as the profile finds them.** What has happened so far; the same
   class of problem has been fixed in #711, #733 and #735 and is back.

## Consequences

- A name costs one intern at the boundary and 4 bytes after. Selector matching, class tests and
  `aria` flag reads become integer operations.
- The generator gains a symbol pass and an output (`symbols`, `symbols.map`). Blobs carry a symbol
  section (a blob format bump, together with [ADR-085](ADR-085-typed-style-values.md)'s).
- The symbol table is process-wide and append-only, UI-thread-interned. Hot reload and Studio re-load
  a blob and remap; live reload of a stylesheet never reuses an id for a different name within a
  session.
- A bug that used to print a name now prints `sym#N` in a stripped build; `tessera symbols` and the
  retained-names builds cover support and development.
- The node record shrinks (4-byte symbols for 16-byte views); the exact figure is measured, not
  assumed.
- Open names (a class from data) still cost an intern per distinct string, on the UI thread. That
  is the price of the open vocabulary and is not hidden.

## Regression checks (gate waived)

The owner accepted this ADR without its measurement gate (2026-12-16): production code does no
identifier work at run time that the compiler can do at build time, whatever a profile says. What
remains of the gate is a set of regression checks that every slice keeps true; none of them blocks
starting work. Byte-identical results (including every golden) and no growth in bytes per node are
required of each slice; the benchmark scene definitions are never edited to make a number move. The
list below is the original gate, now read as "must not regress", and the rows that need a Linux
lane are checked by CI.

1. **Steady frame.** The `intern`, `parse_*` and identifier-string rows of `frame_alloc_probe` are 0
   over the steady frame, the `samples/guibench` probes and the notes sample.
2. **Profile.** `SelectorIndex::match`, `aria_hidden`, `NodeMetadata::element_tag` and the string-keyed
   hash fall out of the top of the WPR/`perf` profile at 3,000 rows; absolute frame time is reported,
   not claimed.
3. **Correctness.** A selector-matching equivalence test (symbols against the old string matcher) over
   a generated corpus of selectors and trees, including `::part()`, attribute selectors and aliased
   tags. A remap test for a blob built against another table.
4. **Names stripped.** The production release builds and passes its test lane with
   `TESSERA_RETAIN_NAMES=OFF`, and the shipped binary contains none of the class or property names of
   the sample (checked with `strings`).
5. **Memory.** `check_memory_budget.py` records the node size and the symbol table size; the node does
   not grow.
6. **Gate.** `check_hot_path_strings.py` passes with an allowlist, and the allowlist has no entry in
   `paint`, `layout`, `frame` after the slices land.

## Migration slices

| # | Slice | Depends on | Risk |
|---|---|---|---|
| 0 | String-op counters in `frame_alloc_probe`; `check_hot_path_strings.py` with today's violations allowlisted | none | low |
| 1 | `SymbolTable`, built-in vocabulary list and generated constants, `TESSERA_RETAIN_NAMES` | 0 | medium |
| 2 | Generator symbol pass; blob symbol section and remap (format bump shared with ADR-085) | 1 | high |
| 3 | Selectors and `StyleNode` on symbols; equivalence test | 2 | high |
| 4 | `NodeMetadata` on symbols and enums; generated setters emit constants | 2 | high |
| 5 | Aria keys and flag bits | 1 | medium |
| 6 | Names-stripped release lane; `tessera symbols` | 4 | medium |
| 7 | Shrink the allowlist to empty for `paint`, `layout`, `frame` | 3, 4, 5 | low |

## Implementation state

Checked against `main` on 2026-12-16; the ADR text above was written before most of this landed.

| Slice | State |
|---|---|
| 1. `SymbolTable`, built-in vocabulary | Done in part: `SymbolTable`, `ClassListTable`, process-wide tables (#1367). Built-in constants come from the ADR-120 content hash, not a canonical list; `TESSERA_RETAIN_NAMES` is not built (see Resolved questions) |
| 2. Generator symbol pass, blob section | Done by a different route: ADR-120 (content-hash ids, `emit_static_names`, constexpr tables). The blob keeps strings and is design-time only, so it gets no symbol section |
| 3. Selectors and `StyleNode` on symbols | Done (#1367): tag, alias tag, id, classes, part list. Attribute selector names and `AttributeView` names are symbols in slice 86e; values stay text, and hand-built views intern at the boundary |
| 4. `NodeMetadata` on symbols | Class and id done (#1367, ADR-120); `NodeIdentity` is 48 bytes. Element tag, part list and component name done: slice 86a (#1879), component-name constants in generated instance hosts and the element-kind symbol cache in capture: slice 86b. Role is parsed at set time into `AriaRole` (slice 86d); the role text stays a borrowed view. Slice 86e: `[role]` and `[aria-*]` selector views carry interned name symbols (role and known aria keys cached), literal generated `set_role`/`set_aria` emit `AriaRole`/`AriaKey` constants (non-canonical identifier roles emit static `kSymbol` constants), and the runtime adds `set_role(Symbol/AriaRole)` and `set_aria(AriaKey)` overloads. `AriaAttribute` storage keeps its name text (649-byte aria table stays unchanged) |
| 5. Aria keys and flag bits | Slice 86d: `AriaKey`, `AriaLive` and `AriaRole` vocabulary (`include/tessera/ui/scene/aria_key.hpp`); boolean and enumerated aria states and `role` parsed at set time into bits/enums (`AriaState` in the `NodeMetadata` slot, `NodeDecor::role_kind`); `aria_hidden`, the accessibility build and scene click/focus/list passes read the parsed state. Slice 86e: generated literals pass `AriaKey`/`AriaRole`/static role symbols instead of strings; codegen's private tables are pinned against the engine enums by `aria_codegen_constants_tests` |
| 6. Names-stripped lane, `tessera symbols` | `tessera symbols` / crash symbol map exist (`src/diagnostics/crash_symbols*`); the lane does not |
| 7. Empty allowlists | Slice 86c landed: `tests/benchmarks/memory/frame_alloc_probe.cpp` and `alloc_per_frame_tests` carry string-op counters (`intern`, `parse`, `identifier_strings`; zero-budget rows in `tests/golden/perf/alloc_budget.json`), and `scripts/check_hot_path_strings.py` (gate `hot-path-strings`) enforces `scripts/hot-path-strings-allowlist.txt` over `src/ui/{paint,layout,frame,accessibility,scene}`. Slice 86d lowered the scene entries where parsed role/aria state replaced literal compares, and slice 86e kept the new `aria_key.cpp` boundary parser outside the scanned patterns. Slice 86f emptied the allowlist for `paint`, `layout` and `frame`: paint reads prepared aggregates (background/mask layers, box/text shadows, filters, clip-path, layer geometry, object-position) with a style boundary reader for the raw/hole fallback; grid values are parsed once per shared computed style in a derived slot (`grid_parsed_style`); keyword compares go through `keyword_equals`/existing keyword readers; the remaining raw-text parsers live in the style boundary (`text_readers.hpp`). The allowlist now holds 22 entries / 192 violations across 17 files in `accessibility` and `scene` only |

## Resolved questions

The owner accepted the ADR and left these to the implementation; each is answered conservatively
(the choice that can be widened later without a format or API break) and the answers are the rule
for the remaining slices.

- **Generator table.** App-wide static ids assigned by the generator, but as **content hashes**
  (31-bit FNV-1a, top bit set), not indices of a project-wide table: ADR-120 decision 2. No shared
  counter, collisions are build errors, and open names intern at run time. This is what is built.
- **Interning table lifetime and ownership.** One process-wide table of each kind (`symbols()`,
  `class_lists()`), leaked on purpose so a node destroyed at exit can still read its names, append-only,
  internally synchronised, owned by no component. A component never owns or resets a table. Static
  ids need no table to agree across modules; dynamic ids are per-process counters and never leave
  the process (never written to a file, a wire message or a blob). The Wasm preview is a separate
  process image with its own tables: ids from a native build are not meaningful there and must not be
  exchanged (text is the interchange form).
- **Hot-reload re-intern policy.** A reloaded stylesheet or edited TSX is re-interned **by text, on
  the fly**, into the live table. The table is never rebuilt or reset in a session, an id is never
  reused for another name, and an old entry is not freed (a session's edits bound the growth). The
  string path (`set_class_name(std::string_view)`, text selectors, the blob loader) exists for
  Studio preview, hot reload, the interpreter tier and hand-written scenes, and is named as such at
  each setter; production generated code calls the constant overload.
- **Blob version.** Typed or symbol-bearing blob contents bump `format_version` under the
  [compiled-stylesheet-v1 compatibility rules](../docs/specs/compiled-stylesheet-v1.md#5-versioning-and-compatibility)
  (reject any other version, no forward reading, goldens regenerated with the layout change). No
  slice before one that changes the blob layout bumps it; the production route is the static tables
  (ADR-120), so a symbol section in the blob is only needed if Studio wants to avoid re-interning,
  and is deferred until measured as needed.
- **Automation ids.** Already numeric (`set_automation_id(std::uint64_t)`), so they are neither
  strings nor symbols; unchanged.
- **Names in production.** Stripping names is a side effect, not a goal, for V1. The tables keep
  their text: diagnostics, accessibility name reads, Studio and tests all read it. Slice 6's
  `TESSERA_RETAIN_NAMES=OFF` lane is optional and last; no slice may depend on it.
- **Bloom filters.** Out of scope: a separate slice if the profile asks for it after matching is integers.
- **Threading.** The tables are safe to intern from any thread (shared lock to look up, exclusive to
  add), which is more than the ADR required. The rule stays "setters run on the UI thread"; a
  background task hands its string over rather than touching a node.
