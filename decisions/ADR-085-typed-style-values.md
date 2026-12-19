# ADR-085: Typed style values and property ids, parsed at prepare time and in generated code

- Status: Implemented
- Date: 2026-12-02
- Area: styling
- Issues: #701, #711, #731, #732, #735, #1281
- Amends: ADR-016, ADR-048
- Evidence: [cascade_typed_readers.cpp](../src/ui/style/computed/cascade_typed_readers.cpp) and [computed_style_text.cpp](../src/ui/style/computed/computed_style_text.cpp) implement typed style values and property ids (#1871 complete).
- Related: [ADR-089](ADR-089-structure-journal.md) (the structural cost this does not address),
  [ADR-086](ADR-086-symbols-not-strings.md) (identifiers as symbols; this ADR's property ids are the
  style half of it), issues #711, #735 slices E and F, #731, #732, #701,
  [compiled-stylesheet-v1.md](../docs/specs/compiled-stylesheet-v1.md),
  [stylesheet-v1.md](../docs/specs/stylesheet-v1.md), PR #1281 (`samples/guibench`).
- Terms: a **declaration** is one `property: value` pair. The **prepared stylesheet** is the
  media-independent form `prepare` produces and the blob serializes. A **hole** is a part of a value
  that is only known at computed-value time: `var()`, a relative unit, `calc()`, `currentcolor`,
  `env()`. A **typed value** is a value parsed into a small tagged record instead of text.
- History: **Accepted** (owner, 2026-12-15, [ADR-141](ADR-141-css-import-scoped-sheets-isolation.md) section 5): every longhand is typed before V1 and the storage deferral below is withdrawn; the measurement gate becomes a regression check. Originally: Proposed, gated on measurement (see [Measurement gate](#measurement-gate)).

## Context

### How a value travels today

```text
CSS text --prepare--> Declaration{property: string, value: string} --serialize--> blob (strings)
blob --load--> PreparedStyleSheet --resolve--> CascadeDeclaration{string, string}
   --cascade--> ComputedStyle delta: vector<pair<string, string>>  --> paint, layout, a11y parse it again
```

- `prepare` already parses every value to validate it (`validate_property_value`,
  `property_value_validation.cpp`) and then **discards the result**. The blob and everything after it
  carry the original text.
- Consumers parse at the point of use. Outside `color.cpp` and `parser.cpp`, `parse_length` has 50
  call sites, `parse_number` 48, `parse_color` 18, `parse_time` 7 and `parse_gradient` 7. Paint reads a
  colour as text, then `parse_color` allocates `lower(trim(text))` and looks it up in an
  `unordered_map<string, ...>` of named colours (`src/ui/paint/paint_properties.cpp`,
  `src/ui/style/color/color.cpp`).
- A style entry is a `pair<string, string>`: 64 bytes on MSVC x64 (80 in Debug), usually spanning two cache lines in a vector, found by
  name. #735 slices E and F stored the delta over a shared defaults table and interned property ids
  inside `StyleDefaults`, but the hot callers still pass names (`raw(style, "opacity")`), so a read is
  a hash of the name plus a `memcmp`, or a binary search with `memcmp`.
- Codegen emits `set_inline_style` calls whose name and value are string literals
  (`src/compiler/codegen/src/nodes/emit_node_attributes.cpp`), so what is known when the code is
  generated is parsed again at every restyle.

### What the profile says

[ADR-089](ADR-089-structure-journal.md) records the flat WPR profile of `samples/guibench` at 3,000
rows (MSVC, release, PDB build, all probes together). The string-shaped entries in it:

| Entry (self time, % of `guibench.exe`) | Share |
|---|---|
| `StyleDefaults::find` | 4.9 |
| `ComputedStyle::find` | 4.3 |
| `memcmp` | 3.4 |
| `ComputedStyle::Properties::const_iterator::advance` | 2.5 |
| `style::lower_bound_in` | 1.3 |
| `ComputedStyle::find_normalized` | 1.2 |
| `MatchedStyleMemo::find` | 1.0 |
| `isspace` and `detail::trim` | 1.5 |
| string-keyed `_Hash` (`unordered_map<string, ...>`) | 0.5 |
| **Sum** | **about 20** |

That sum is an upper bound on what string handling costs here, not on what this ADR removes: ids
remove the lookups, typed values remove the parsing, and some of these entries have other causes. It
is also a constant factor. The O(rows) cost of a structural change is [ADR-089](ADR-089-structure-journal.md)'s
subject and does not move with this one.

## Decision

Parse a value once, where it is known, and carry the result. Three places know a value: the stylesheet
at `prepare`, the generated code at `tessera_codegen`, and a setter at run time. They all call the
one parser of the engine.

### 1. Property ids

A **`PropertyId`** (`uint16`, dense) names every registered longhand. It is generated from a single
canonical property table that also drives the registry, the value grammar and the blob, so the sets
cannot drift (the same idea as the registry-built `StyleDefaults`, made static). The generated header
exposes `enum class PropertyId : std::uint16_t` and, per keyword-valued property, its own
`enum class` of keywords (`Display`, `Position`, `Overflow`, ...) so a consumer's `switch` is
exhaustive under `check_switch_exhaustive.py`. Ids are ordered by name and the blob records the table
version. A custom property (`--x`) is a **symbol** of [ADR-086](ADR-086-symbols-not-strings.md), not a
`PropertyId`.

### 2. Typed values

```cpp
struct ComputedValue {               // 8 bytes
    PropertyId   id;                 // 2
    ValueTag     tag;                // 1: None, Keyword, Number, Integer, Length, Percent, Color,
                                     //    Time, Angle, Symbol, Ref, Raw
    Unit         unit;               // 1: px (the only unit after resolution), deg, s, ms, ...
    std::uint32_t payload;           // 4: f32 bits, enum value, RGBA8, symbol, or an index
};
```

- A delta is a vector of `ComputedValue` sorted by id: 8 bytes per entry (eight per cache line)
  where it is 64 today, found by an integer search or, for the hot ids, an id-indexed read of the
  shared defaults.
- **Ref** points into an immutable typed-aggregate table shared by the sheet (gradients, shadows,
  background layers, transforms, grid templates, filters). The parsers for these already return
  structs (`background_layers.cpp`, `gradient.hpp`, `transform.hpp`, `filter_value.hpp`); this
  moves the call from use to `prepare` and keeps the struct. **Raw** is the fallback for a value the
  typed form cannot hold yet; the property then keeps working on text, one property per slice.
- **Colour.** Literal `#rgb`, `rgb()` and named colours that are exactly representable as RGBA8 are
  stored inline. A colour that is not (`oklch()`, `color-mix()`, wide gamut, an alpha that does not
  round-trip) is a **Ref** to a float RGBA entry, so no pixel changes. This is a gate item, not a
  detail: goldens must stay byte-identical.

### 3. Prepare produces typed declarations with holes

`Declaration` gains a parsed value. A value without holes is final at `prepare`. A value with a hole
keeps a small structure: the `var()` name (a symbol), its fallback (itself a parsed value), the unit
to resolve (`em`, `rem`, `vw`, `%`), or a `calc()` tree. The cascade substitutes and resolves the
holes, as it already does for text, and writes a `ComputedValue`. Percent lengths stay typed
`Percent` for Yoga, which takes them natively.

The blob (`kStylesheetBlobFormatVersion` 2 to 3, `kStylesheetEngineSchemaVersion` 4 to 5) stores the
typed form and the aggregate table. It stores value text only for `Raw`. The loader rejects older
blobs; `regenerate_assets` rewrites the committed ones. `value_to_text` prints a typed value back for
the designer's `style.info`, the same way the resolve step already prints a selector back
(`selector_text.cpp`), so provenance does not need the text in the artifact.

### 4. Generated code emits typed setters

For an inline style literal, codegen resolves the property and value at generation time and emits a
typed call: `set_inline(PropertyId::Width, ComputedValue::px(12.0f))`. A dynamic value goes through
`set_inline(PropertyId, std::string_view)`, which parses **at the call** and stores the typed result,
never at the next paint. The compiler already rejects a style it cannot lower
(`TESSERA_CODEGEN_UNSUPPORTED`), so an unknown property or invalid literal becomes a generation-time
error with a source location instead of a dropped declaration at run time.

### 5. Theme tokens

A theme token's text is parsed to a typed value when the theme is applied or switched (once per
switch, not once per node per frame), and `var(--token)` resolves to it.

### 6. Consumers read typed values

```cpp
float opacity = style.number(PropertyId::Opacity);          // no parse, no string
rhi::Color fill = style.color(PropertyId::BackgroundColor);  // currentcolor resolved by the cascade
Display d = style.keyword<Display>(PropertyId::Display);
```

`raw(style, "opacity")` and the `parse_*` call sites in paint, layout, text and a11y are replaced as
each property migrates. After a property's slice lands, `parse_*` of that kind is called only from
`prepare`, the setters and the loaders.

### 7. What stays a string

Keyword values that are open-ended names (`font-family`, `animation-name`, `content`, a custom
property's raw token stream) are **symbols** (interned names, ADR-086) or `Raw`. User-visible text is
not a style value.

## Alternatives considered

1. **A constexpr CSS parser in C++.** CSS is an external file and the generator already runs the
   engine's parser over it. A second constexpr parser would have to match the first byte for byte
   (two sources of truth), and the compile-time allocation rules mean its result cannot be the engine's
   own structures. The generated blob is already the compile-time artifact. Rejected.
2. **Cache the parse of each interned string.** A `string pointer -> parsed value` cache beside the
   style removes the repeated `parse_*` calls with no format change. It keeps text in the blob and in
   the delta, keeps the name lookups, and is a cache that the typed form later deletes. Acceptable as a
   stepping stone for one property if the blob change is delayed; not the end state.
3. **Typed only for the hot properties, strings elsewhere.** This is the migration path (`Raw`), not
   an end state: a half-typed delta needs both representations forever.
4. **Resolve everything at prepare.** Impossible for `var()` (themes switch at run time),
   `currentcolor`, `inherit`, container and viewport units. Holes are the honest model.

## Consequences

- The cost of a style value is paid where it is authored, once. The steady frame does no
  `lower`/`trim`/`isspace` and no hash of a property name.
- A style delta is about an eighth the size, so the memory and cache effects #735 measured (the
  per-node style past L2) shrink further, and `StyleInterner` shares smaller blocks.
- The blob format changes and every committed blob golden is regenerated; `format_version` and
  `engine_schema` bump, so a blob written by an older engine is refused with a typed code.
- Every property migrates in its own slice with its own tests; until then it is `Raw`, so the system
  is always working.
- A typed value must round-trip: `parse(text) -> value -> value_to_text -> parse` is a fixed point,
  tested per type.
- Designer and Studio keep working from `value_to_text`. A difference from authored spelling
  (`#ff0000` printed as `#f00`) is accepted; provenance already is "text only" for selectors.

## Measurement gate

Accept only when all of these hold. Repeat on Linux GCC (the #735 numbers are Linux) before the ADR is
accepted.

1. **No parse in the steady frame.** A counter on `parse_color`, `parse_length`, `parse_number` and
   `parse_time`, compiled into the test builds, reads 0 for the migrated properties over a
   `frame_alloc_probe` steady frame and over the `samples/guibench` repaint probes.
2. **Profile.** In the same WPR/`perf` profile of `samples/guibench` at 3,000 rows, the entries in the
   table above fall from about 20% of self time to under 5%. Absolute frame time is reported with it,
   not claimed.
3. **Pixels.** All lavapipe goldens are byte-identical, including the colour-function and wide-gamut
   cases, and the notes sample's.
4. **Blob.** `load(serialize(prepare(x))) == prepare(x)` for every committed stylesheet and a
   generated corpus, with typed values; a typed round-trip test per type.
5. **Memory.** `check_memory_budget.py` records the per-node style delta before and after; the
   allocation count of a restyle does not rise (`check_alloc_budget.py`).
6. **Generation errors.** An invalid inline literal fails `tessera_codegen` with the source location.

## Migration slices

| # | Slice | Depends on | Risk |
|---|---|---|---|
| 0 | Counters on `parse_*`, and the guibench profile as the baseline | none | low |
| 1 | Canonical property table, `PropertyId`, generated header, registry driven from it | 0 | medium |
| 2 | `ComputedValue`, typed delta behind `ComputedStyle`'s existing API (`find` keeps working over `Raw`) | 1 | high |
| 3 | Scalar types parsed at `prepare`: colour, length, number, time, keyword; blob v3 | 2 | high |
| 4 | Consumers migrate by property family (paint colours, box lengths, text, opacity, layout keywords) | 3 | medium |
| 5 | Aggregates (background layers, gradients, shadows, transforms, filters) as `Ref` | 3 | medium |
| 6 | Codegen typed inline setters; theme tokens typed | 3 | medium |
| 7 | Delete `StyleDefaults` string tables and the text paths of migrated properties | 4, 5 | low |

## Owner decisions (2026-12-04)

- **Colour storage:** always a float RGBA entry in the table (one path; no inline RGBA8).
- **Keywords:** one shared keyword space with a per-property mask, not a generated enum per property.
  Exhaustive `switch` checking is therefore done per property by a test over the mask, not by the
  compiler.
- **Raw:** not allowed in V1. Every registered longhand is typed before the measurement gate passes.
- **Order:** after the [ADR-089](ADR-089-structure-journal.md) measurement work (done: the struct3 gate of
  8 ms is met, see [perf-adr-085-089-baseline.md](../docs/design/perf-adr-085-089-baseline.md)).

## Implementation notes

- **Slice 1 (done).** `include/tessera/ui/style/core/property_list.def` is the one canonical list: 158
  longhands (the 120 physical ones plus the logical, animation, transition, text-decoration, list and
  table ones that used to be registered in three other files), each with its initial value and
  inheritance, sorted by name. `property_id.hpp` builds `PropertyId`, `kPropertyTable` and a
  `constexpr property_id(name)` from it and static-asserts the order. `PropertyRegistry` is built from
  `kPropertyTable`, so the registry, the ids and `StyleDefaults` (whose ids are sorted-name order) cannot
  drift: `property_id_tests` checks that the registry holds exactly the table, that `StyleDefaults::id`
  equals the `PropertyId` for every property, and that initial values and inheritance match. Shorthands
  stay in the registry. Comments that sat above entries of the old table now sit above whichever entry
  followed them in the sorted list.
- **Slice 2, first step (done).** `typed_value.hpp`: the eight-byte `ComputedValue` (`PropertyId`,
  `ValueTag`, `Unit`, payload), a shared `KeywordTable`, a `ColorTable` of float RGBA entries
  (deduplicated by exact bits), `parse_typed_value` for the scalar forms (keyword, number, px length,
  percentage, time, angle, colour) and `value_to_text`. Anything that needs a hole (`var()`, `calc()`,
  a relative unit) or an aggregate returns nullopt. 129 of the 132 non-empty initial values in the
  canonical list type as scalars and survive the text round trip (`computed_value_tests`). A colour
  prints as its 8-bit CSS spelling; the table keeps the exact floats.
- **`ComputedStyle::find(PropertyId)`.** Same answer as `find(name)` without the name normalisation
  and, over a canonical `StyleDefaults` (`canonical()`), with the default read by index instead of by
  hashing the name. The 76 literal `find("...")` call sites in paint, layout, text, accessibility and
  scene now use it. Measured: struct3 7.19 to 7.10 ms (A/B, three alternating runs), about 1%.
- **Finding that changes the plan.** `ComputedStyle::derived` already memoizes what paint and text
  parse (one slot per shared style), so the steady frame does not re-parse; what is left of the
  string-keyed lookups is the `find` calls on properties nobody memoizes. The 16% share in the struct3
  excess came mostly from those, and it is now smaller. Storing typed values in the delta (the rest of
  slice 2, then slices 3 and 4) is therefore a memory and correctness gain (no `Raw`, one parse at
  `prepare`, typed designer output) more than a frame-time one; re-measure the lookup share before
  committing to the storage change.

### Slice 2 storage change: measured, not done (2026-12-04)

Moving the delta behind `ComputedStyle` from `vector<pair<string, string>>` to typed entries was
re-examined before starting, as the notes above required:

- **Memory.** Styles are shared: the interner folds the 48,000 nodes of the 3,000-row guibench scene onto
  a few hundred storages, and `ComputedStyle` itself is 16 bytes per node. The per-node cost is
  elsewhere: `Node` 320 bytes, `RetainedNode` 336, `StyleNode` 216, `LayoutInput` 96, `LayoutBox` 48, plus
  the Yoga node, the style-tree slot and the read-model entries (about 2.9 KB per node in total, see the
  baseline note). A typed delta shrinks none of those.
- **Time.** String lookups (`find_normalized`, `find`, `lower_bound_in`, `StyleDefaults::id`) are
  4 to 5% of the self time of the struct and filter profiles, and `find(PropertyId)` already took the
  hot literal reads (7.19 to 7.10 ms). The ceiling for the storage change is a few percent of a frame.
- **Cost.** `delta()`, `Properties` iteration and `Entries` are used by the cascade, the interner, the
  digest, the transition diff and the designer, and the public API baseline carries them.

**Follow-up the same day, measured.** A by-id position index per shared storage (`ComputedStyle::IdIndex`, built on
first read, dropped with the other derived values on a write) makes `find(PropertyId)` one array read instead of a
binary search over name strings, with no change to the entries or the API. Pinned guibench, 3,000 rows, UI-thread
ms: filter 3.19 to 3.12, sort 3.31 to 3.25, idle 0.68 to 0.67 (about 2%, the ceiling this section predicted).

- **Slice 2, typed delta storage (done, 2026-12-15).** `ComputedStyle::Storage` now carries the typed
  delta as a `PropertyId`-sorted `std::vector<ComputedValue>` behind the existing text API
  (`find`, `delta()`, `properties()`, `Entries` stay source-compatible). `set_typed(PropertyId,
  ComputedValue, text)` writes a typed entry alongside the text that `find` returns; a raw write
  clears the typed entry for that property; writing the default drops both. `find_typed(PropertyId)`
  and `typed_delta()` read the typed entries; raw/unsettled values (holes, relative units,
  aggregates, unregistered/custom names) simply have no typed entry, so the text fallback keeps
  working. Copy-on-write, the interner hash/equality, `equals`, `erase`, `erase_all`, `merge_missing`
  and inherited-property copies carry the typed entries. Tests: `style_delta`. The text projection
  remains until the consumer slices (#1807 slices 4-7) migrate and delete it.
With the paint-side fixes in [perf-adr-085-089-baseline.md](../docs/design/perf-adr-085-089-baseline.md) the
string-keyed reads left in the profile are each under 1%, which is the evidence for keeping the storage as it is.

So the storage change is deferred until something needs it for correctness (typed validation of a
value at prepare time, a typed `style.info`), not for speed or memory. The per-node memory that
matters is `RetainedNode`, `Node` and `StyleNode`, which ADR-088 (resolution at build time) and a
slimmer retained layout node attack, not this ADR.

- **Slice 3 (done, 2026-12-15).** `Declaration::typed` carries the eight-byte `ComputedValue` with
  indices into `PreparedStyleSheet::typed_tables`; `Preparer` calls `parse_typed_value` once per
  expanded declaration (and per keyframe step) and stores the result. Holes (`var()`, `calc()`,
  relative units, colour functions), aggregates and custom properties keep `ValueTag::None` and
  stay raw. The scalar parse counters cover length/number/time as well as colour. Blob
  `format_version` is **3**: the keyword and colour tables precede the layers and every declaration
  gains the eight typed bytes; the loader validates id/tag/unit/table bounds and rejects older v2
  blobs with `UnsupportedFormatVersion` (the compatibility rule of
  `docs/specs/compiled-stylesheet-v1.md` section 5). `CompiledStyleSheet` owns one table per resolved
  sheet, remaps declarations and keyframes when `append_sheet` combines sheets, and an attached
  sheet keeps typed values only when its tables are content-equal to the host's (otherwise its
  declarations keep the text path until slice 4 resolves table ownership). `CascadeDeclaration`
  carries the typed value; `CascadeTable::add_declarations` takes `keep_typed` (false for that
  attached-sheet fallback); `compute_style` feeds typed declarations through `set_typed` while CSS
  wide keywords keep their cascade handling and the text projection is unchanged. `flatten` and
  `materialize` copy tables and typed values so the static-table model still serializes byte-equal
  to a prepared sheet. Tests: `stylesheet_blob` (typed scalar round-trip per kind, tables equal
  after load, typed cascade, prepare-time counters and no length/number/time parse in compute;
  colour's computed-value `currentColor` context parse remains a slice-4 consumer), `computed_value`,
  `static_stylesheet` and the existing cascade/import/host style tests.

- **Slice 4 (done, 2026-12-15).** `ComputedStyle::Storage` carries a shared pointer to the sheet's
  `TypedTables` (owned by `CompiledStyleSheet`; `append_sheet` copies before extending, so styles
  keep an immutable table). `CascadeTable::set_typed_tables` carries it through `compute_style`,
  which attaches it before `resolve_variables` (so the colour-function context reads a typed
  `color`). `StyleDefaults` parses the canonical initial values once at registry construction
  without incrementing the author-text counters; `ComputedStyle` exposes `typed_color`,
  `typed_keyword` and `effective_typed` (typed delta entry, else the typed initial; raw delta entries
  return null so the text fallback still handles `var()`, `currentColor` and holes). `ComputedStyle`
  equality and the interner key typed styles by their table identity. Migrated consumers: paint
  colours/opacity/lengths/border keywords (`src/ui/paint/paint_properties.cpp`,
  `paint_typed.hpp`), layout lengths/percent/keywords/numbers (`layout_length.cpp`,
  `layout_style.cpp`, `layout_tokens.cpp`, `layout_block_fill.cpp`, `layout_font_size.cpp`,
  `layout_measure.cpp`, `table_model.cpp`), text metrics/keywords (`text_measure.cpp`), a11y
  display/visibility (`a11y_tree.cpp`), and the computed-value `color` context (`var_color.cpp`).
  Tests: `typed_style_consumers` (typed colour/keyword/default reads, zero length/number/colour
  parses in paint, text and layout, and raw `var()` fallback), `style_delta`, `stylesheet_blob`,
  `layout`, `table_layout`, `text_measure`, `a11y_tree`.
- **Slice 5 (done, 2026-12-15).** `TypedTables::aggregates` (`AggregateTable` in
  `typed_tables.hpp`) stores `AggregateKind` + canonical text + the parsed value (`BackgroundLayerList`,
  box/text shadow lists, `Filter`, `BackdropFilter` and the parsed transform-family specs in
  `transform.hpp`), deduplicated by kind and trimmed text in first-use order; `ValueTag::Ref`
  payload indexes it and `value_to_text` returns the text. Prepare parses background/mask layers,
  shadows (`shadow_values.cpp`), filters and transforms (transform value parsing in
  `transform_value.cpp`, evaluation in `transform_eval.cpp`) once; `none` and CSS-wide keywords stay
  keywords, and `var()`/relative-unit holes stay raw. `ComputedStyle::aggregate(PropertyId)` reads the
  style table or the registry's typed initial (the default `transform-origin` is typed too).
  `AggregateTable` copies/compares/remaps on `append_sheet`, attached sheets keep the typed path only
  when their tables are content-equal, and the blob format is **4** (aggregate table after colours;
  loader reparses the text and rejects malformed entries/older versions). Static stylesheet tables
  carry `StaticAggregate{kind,text}` and reparse once at materialize. Consumers read the typed value
  in paint filters/layers/shadows and scene transform sync, with the text fallback unchanged for
  holes and hand-built styles. Tests: `typed_aggregates` (parse/dedup, prepare counters, cascade/
  append/intern, consumer zero-parse, text-fallback, blob v4 round-trip and v3 rejection),
  `computed_value`, `stylesheet_blob`, `static_stylesheet`, `transform`, paint/shadow/filter/
  gradient/mask suites, and the `theme_golden`/`style_remainder_golden`/`paint_shadow_cpu` goldens.
  Remaining: slices 6-7.
- **Slice 6 (done, 2026-12-15).** `ComputedValue` has self-contained constexpr scalar factories
  (`px`, `percent`, `number`, `integer`, `seconds`, `millis`, `deg`) and `property_id.hpp`
  exposes `property_enum_name`; `NodeMetadata`/`Node` gain typed inline setters
  `set_inline_style(PropertyId, ComputedValue)` (static generated form, no parse) and
  `set_inline_style(PropertyId, std::string_view)` (dynamic form, parsed once at the call, with
  table-backed values left on the canonical text setter). Codegen keeps its IR-only dependency:
  `CodegenOptions::inline_style_resolver` is a plain callback seam implemented by the CLI
  (`tools/codegen/inline_style_resolver.hpp`) over `PropertyRegistry` and `parse_typed_value`;
  static literals are validated and emitted as `PropertyId::<longhand>` + `ComputedValue`
  factories (shorthands expand to their longhands), dynamic declarations use the `PropertyId` +
  text setter, and unknown properties or invalid literals fail `TESSERA_CODEGEN_UNSUPPORTED` with
  the node's `file:line:column`. Table-backed values (keywords, colours, aggregates) keep the
  text setter because the inline table owns no sheet-local tables to intern their payloads into.
  Theme tokens are parsed once by `prepare_theme_stylesheet` into the
  prepared sheet's typed tables; `CompiledStyleSheet` collects them into `TypedThemeTokens`,
  remaps them across `append_sheet`, and hands them to `resolve_variables`, which types a property
  whose declaration is exactly `var(--token)` without reparsing and attaches the sheet tables;
  nested/relative/deferred (`light-dark()`) values keep the text path. Tests: `codegen_typed_style`,
  `typed_inline_style`, `typed_theme_tokens` (parse once per prepare/switch, zero parses per
  compute, typed reads, text fallback, source-located generation errors), plus the codegen base
  golden and existing style/theme suites. Remaining: slice 7.
- **Slice 7 (tracked by #1871, split into sub-slices; each deletes what it replaces).**
  7a (done): the window chrome bar writes its scalar geometry through the typed setters. The host
  root size stays on borrowed text buffers: a typed root declaration owns its canonical text (an
  extra per-host allocation that moved the `cold_path_probe` theme_switch budget) and changed the
  animation contact sheet's reduced-motion cell, so it waited for 7c (now typed pixels). Keyword,
  colour and aggregate inline values had no self-contained typed form (their payloads indexed
  sheet-local tables) and a typed inline declaration owned its canonical text, so the rest of the
  production callers waited for 7b (typed inline keyword/colour/aggregate values, then the text
  overload is renamed for text-as-input paths) and 7c (typed inline declarations stop owning text).
  7d (done, 2026-12-17): `StyleDefaults` holds no strings. Names and text initials are views into
  the canonical `kPropertyTable` from `property_list.def`, ids are the `PropertyId`s compiled from
  the same table, and the typed initials are parsed once into an id-indexed array when the table is
  built. The owned-name/initial `Slot` vector, its name-hash index and `StyleDefault` are deleted;
  `find`/`initial_of` return `StyleValue`, and `PropertyRegistry::build_defaults` no longer copies
  its map. Tests: `property_id` (canonical names/initials/id round-trip, absent empty initial),
  `style_delta`, `cascade`, `typed_style_consumers`, `typed_inline_style`, `stylesheet_blob`,
  `typed_theme_tokens`, `app_host_chrome`, `app_host_theme`, and the CPU/null goldens
  (`cpu_wide_golden`, `stream_dashboard_golden`).
  7b (done, 2026-12-18): self-contained typed inline keyword, colour and aggregate values.
  `ValueTag` gains `InlineKeyword` (an ADR-086 `Symbol` in the payload), `InlineColor` and
  `InlineRef`, whose payloads index the process-wide append-only `inline_typed_tables()`
  (`typed_tables.hpp`; defined in `tessera_scene`, `src/ui/scene/inline_value_tables.cpp`, with the
  `inline_keyword_value`/`inline_color_value` builders). `parse_inline_typed_value` parses a
  keyword, colour or aggregate once at the setter call into those forms; `ComputedStyle::typed_keyword`/`typed_color`/`aggregate` and the layout/paint readers accept the
  inline tags, and
  relative units, open-ended values and invalid text keep a borrowed text declaration.
  `Node::set_inline_style(name, value)` is renamed `Node::set_inline_style_text` and kept only for
  text-as-input paths (Studio preview/overrides, hot reload, the interpreter, `NodeBuilder::style`);
  the app host, window chrome, overlay host, live capsule, tree chart, `InlinePx`, codegen and
  sample/bench callers use `set_inline_style(PropertyId, ...)`. Codegen emits the typed property
  setter for table-backed literals (literal text parsed once at the call) and
  `set_inline_style_text` only for custom properties and holes. `kMaxInlineStyleDeclarations` rises
  to 20 because shorthands now expand to longhands on window chrome. Tests: `typed_inline_style`,
  `codegen_typed_style`, `app_host_chrome`, `tree_chart`, `live_capsule_component`,
  `node_metadata`, `overlay_host`, and the `window_chrome`/`live_capsule`/`tree_chart` goldens.
  7c (done, 2026-12-18): typed inline declarations stop owning canonical text.
  `InlineStyleDeclaration` becomes a 40-byte tagged union storing either borrowed text views or a
  `PropertyId` + `ComputedValue`, and `InlineStyleTable` drops its `inline_owned` string and
  `owned_values` array; `inline_value_text` derives CSS text on demand for readers (the style pass,
  backdrop request, tests, benchmarks). `declaration.value()` is empty for a typed declaration and
  `name()` is the static canonical property name; removal matches by name either way. The app host
  root `width`/`height` now write typed pixels with no host-owned text buffers. Tests:
  `typed_inline_style`, `app_host_chrome`, `node_views`, `layout_gate`, `app_host`.
  7e (done, 2026-12-18): `ComputedStyle` text entries are a derived view, not storage. `Storage`
  holds only the raw delta (open-ended or unsettled values) and the typed delta; the merged text
  view is cached lazily in `DerivedSlot::TextDelta` and invalidated by every write. `find`/
  `find_normalized`/`properties()` read raw first, then derive text from typed values and their
  tables, then the registry initial; `set(name, text)` writes registered values as self-contained
  inline typed values. A typed keyword/colour/aggregate inherited from a style computed by another
  sheet is rebased onto the child's tables or the inline tables (`rebase_typed_value`) for
  implicit, explicit `inherit` and invalid-`var()` inheritance, so no payload index crosses table
  spaces. New readers `raw_delta`, `find_typed`, `effective_typed`, `aggregate`, `aggregate_text`,
  `keyword_or_raw`, `value_text` and `attach_typed_tables` replace the frame-path text readers
  across paint, layout, text, animation/transition, accessibility, scene transform/scroll and frame
  interpolation; the migration deleted the stored-text readers they replaced. Tests: `style_delta`,
  `cascade`, `computed_value`, `style_hot_path`, `style_custom_block`, `style_matched_memo`,
  `style_property_typed`, `style_var`, `style_deferred_shorthand`, `typed_style_consumers`,
  `property_effects`, `scene_style_attach`/`metadata`/`memo`, the animation/transition/frame
  pipeline suites and the CPU/null goldens.
  7f (done, 2026-12-18): the remaining style text parses leave the scene/frame/layout paths.
  Layout resolves typed lengths in every unit (relative, viewport and container units included);
  `border-spacing` and `scrollbar-color` have typed aggregates; keyframe and paint-sample
  transforms interpolate typed `TransformValue`s normalized once at animation start; frame
  interpolation reads typed opacity, colours and transforms instead of `parse_color`; window
  chrome colour literals enter the typed model once through the inline parser. The replaced text
  parsers in `layout_length`/`layout_measure`/`table_model`/`layout_tokens`, frame interpolation,
  paint properties, animation runtime/keyframes and window chrome model are deleted. The parse
  counter reads 0 across all `ParseKind`s over the `frame_alloc_probe` steady rows (idle, paint,
  scroll, animation), `alloc_per_frame_tests`, and layout/paint/text consumers of typed hand-built
  styles (`typed_style_consumers`); memory probes are unchanged (279 bytes/node, zero growth).
  Tests updated: `parse_counters`, `typed_inline_style`, `typed_style_consumers`,
  `typed_aggregate`, `computed_value`, `stylesheet_blob`.
  7g (done, 2026-12-18): raw/untyped fallback interpolators in paint and animation are now
  conservative holes only. `clip-path` has a typed `ClipPathValue` record with one shared parser
  (`clip_path_values.cpp`); `mask-mode`/`-origin`/`-clip`/`-composite` and `object-position` join
  the aggregate table (`AggregateKind` 17-21; engine schema 7), and paint readers for shadows,
  clip-path, background layers/geometry, filters, backdrop-filter, mask layers/geometry and
  object-position read the typed value first. `SampledPaintValues`/`SampledRawPaintValues` carry
  the typed paint-only keyframe samples (shared with the paint sample, applied as a lazy
  `ComputedStyle` paint overlay); keyframes sample typed paint records and scalars with typed
  interpolation/formatters (`paint_typed.cpp`, `paint_format.cpp`), and the overlay writes only
  typed declarations. The old paint clip-path grammar and the duplicate text shadow/clip/geometry
  parsers are deleted or delegate to the typed parser; keyframe text fallback is reached only when
  an endpoint is a real hole (`var()`, `calc()`, relative unit or open grammar), which keeps the
  documented raw fallback. `typed_paint_animation_tests` runs steady frames of every paint-only
  animation property and asserts zero parses for all `ParseKind`s; `frame_alloc_probe` and
  `alloc_per_frame_tests` stay at zero parses, memory rows are unchanged, and
  `typed_aggregates`/paint/shadow/filter/mask/clip-path/animation/transition/frame suites pass.
  Conservative fallbacks kept for genuinely untyped/open grammars only: the text entry points of
  `shadow_interpolation`, `clip_path_interpolation`, `gradient_interpolation`,
  `layer_geometry_interpolation` and `transform_interpolation` (raw holes and direct text
  callers), `keyframe_text` (unmatched/mismatched/registered unsupported endpoints),
  `composition` (a boundary text form) and transition-start snapshots; none is reached by a typed
  steady frame. Remaining for #1871: none.
