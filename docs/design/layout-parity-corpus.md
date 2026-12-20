# Layout parity corpus and baselines

Status: implemented (ADR-143 slice 1). Test-only: no engine file is touched. The corpus pins what the
current engine produces so the formatting-context rewrite of
[ADR-143](../../decisions/ADR-143-layout-formatting-contexts.md) can be held to it. The parity gate
it feeds is [ADR-143 section 5](../../decisions/ADR-143-layout-formatting-contexts.md#5-the-parity-gate).
The engine it records is described in [`layout.md`](layout.md); the node and arena numbers it quotes
are in [`node-footprint.md`](node-footprint.md).

## 1. What is here

| Piece | Where | What it is |
|---|---|---|
| Corpus | `tests/layout_parity/corpus_*.cpp` | 185 deterministic cases as data (a `LayoutInput` tree, a viewport, a measurer) in seven groups |
| Snapshots | `tests/golden/layout/` | the boxes of every case, as text, produced by the current engine |
| Edit scripts | `tests/layout_parity/edit_script.*` | the randomized sequences of the old clean-children suites (column and row) as engine-neutral data |
| Baselines | [`tests/golden/perf/layout_parity_baseline.txt`](../../tests/golden/perf/layout_parity_baseline.txt) | integer work counters per case and per list scenario, and the node ledger |
| Harness | `tests/layout_parity/layout_parity_tests.cpp` and the `tessera_layout_parity` library | lays everything out through a `Driver`, compares, and rewrites on `--update` |

Nothing in the corpus names the old engine. The only engine-specific code is `parity_driver.cpp`, which wraps
the public `LayoutEngine` (`layout`, `layout_update`, `layout_subtree`), and the counter probe
(`parity_baseline.cpp`), which reads the per-context counters ADR-143 renamed the four old layout
counters to in slice 7.

## 2. The corpus

Cases are grouped by snapshot file. Ids are numbered in pre-order by `finish_ids` (never by the
evaluation order of a nested call, which differs between compilers), except in the retained group,
where they are explicit so a node keeps its id across frames.

| Group (snapshot) | Cases | Covers |
|---|---|---|
| `flex` | 35 | row and column, grow and shrink, basis, wrap and the six `align-content` values, `wrap-reverse`, `order`, `gap`, `justify-content`, `align-items`/`align-self`, reversed directions |
| `flex_more` | 33 | min/max, percent sizes and padding/margin, aspect ratio, auto margins, padding and border in both box models, baseline alignment (stub and face), nesting, `direction: rtl`, relative offsets, `display: none`, root sizing, scroll containers |
| `block_text` | 37 | block fill (the rules of `layout_block_fill.cpp`, no margin collapsing), `display: contents` flattened by a block parent, text leaves measured by the stub **and** the FreeType face (`_stub`/`_font` pairs): wrapping, line height, `nowrap`, spacing, transform, Unicode, the text-fit fact |
| `grid` | 30 | fixed, `fr`, `minmax`, `repeat`, auto-fill/fit, spans, named lines, areas, dense flow, implicit tracks, alignment, content tracks (auto, min/max-content, text), nested grids, grid in flex and flex in grid, an absolute child |
| `table` | 24 | auto and fixed layout, spacing, collapsed borders, `colspan`/`rowspan`, row groups and their reordering, captions, columns, anonymous boxes, alignment, nested tables, tables in flex |
| `contents_absolute` | 20 | `display: contents` hosts (nested, with wrap, with absolute children, in block and grid), absolute and fixed positioning, hidden subtrees, `layout_subtree` |
| `retained` | 6 | multi-frame cases through `layout_update`: insert, remove, reorder, text edit, resize, `display: none`/`contents` toggles, a container changing its context, grid items and table rows and spans, an absolute child toggled |

Two cases are marked for the intended deltas of [ADR-143 section 6.3](../../decisions/ADR-143-layout-formatting-contexts.md#63-intended-behavior-deltas):
`nested_grid_content_track_D1` (a grid inside a content-sized track of another grid) and
`absolute_child_D2` (an absolute child of a grid). They record the **current** behavior. If the swap
changes either, that is the owner-approved delta and the PR changes exactly those snapshots and says
so; any other snapshot change is a parity failure.

A case that needs the real face loads `tests/fixtures/fonts/NotoSans-Regular.ttf`, the same
fixture the text tests use. Cases in the corpus are data: adding one is adding an entry to a
`corpus_*.cpp` file, then regenerating (section 6).

## 3. Snapshot format

```text
case row_grow_ratios viewport=400x200 measurer=stub
  1 0 0 400 200 ins=0,0,0,0 fit=U
  2 0 0 116.671875 40 ins=0,0,0,0 fit=U
```

One line per box in result order: id, x, y, width, height (absolute, unrounded, as `LayoutBox`),
`ins` (content insets: padding plus border) and `fit` (the text-fit fact: `U`nknown, `F`its,
`O`verflows). A multi-frame case prints `frame N` before each frame's from-scratch boxes, and a
`subtree <id>` block for a `layout_subtree` run.

Numbers are **quantized to 1/64 px and printed from the integer** (`quantize` in
`parity_format.cpp`: round to sixty-fourths, then print the exact decimal), never through printf or
stream float formatting, so the files are byte-identical on MSVC, gcc and clang. 1/64 px is far
below the 0.001 px tolerance of the differential test but far above float noise, so a snapshot only
changes when a box really moves. The snapshots are the *pre-snap* layout: ADR-143's "exactly equal
after snapping" is checked by the differential test against the oracle (slice 3), which compares full
floats, not by these files. Line endings are LF (`.gitattributes`); the reader also ignores CR.

For every frame of every case the harness also requires the incremental path (`layout_update` on a
retained engine) to equal a from-scratch `layout`, so a snapshot can never record a retained-tree
bug as expected output.

## 4. Edit scripts

`edit_script.hpp` models the clean-children fixtures: a body of items (a row of leaves, a leaf with
kids, an item inside a `display: contents` host, as a component is), in the **column** family
(`the old clean-children suite`: a column body of row items) or the **row** family
(`the old row clean-children suite`: a row body of column items, with auto width, grow, baseline and
centred items). A script is the initial model plus a list of steps of ops (`Noop`, `AddLeaf`,
`RemoveLeaf`, `SetLeafSize`, `SetItemSize`, `InsertItem`, `RemoveItem`, `SetRootWidth`,
`ToggleAbsolute`). Three things are what make it engine-neutral:

- the generator uses `std::mt19937` and `rng() % bound` only (both exactly specified), so a seed is
  the same script on every platform; `describe()` prints the whole script and its digest is in the
  snapshot, so a generator change is visible;
- `apply()` applies an op to the model and `build_input()` translates the model to a
  `LayoutInput`; a old-engine-direct oracle translates the same model to old engine nodes instead;
- ops carry indexes and values, never node handles.

`sequences.txt` pins 30 sequences of 60 steps per family: per sequence the digest of the script,
the digest of every step's from-scratch boxes and the final box count. The harness plays each step
through a retained engine and a from-scratch one and fails on the first step where they differ. The
60-by-120 differential of slice 3 replays the generator with larger counts against the oracle and
needs no snapshot.

## 5. Baselines

[`layout_parity_baseline.txt`](../../tests/golden/perf/layout_parity_baseline.txt) holds integer
counters only; no wall clock is asserted anywhere in the corpus.

- `visits <name> computed measured cache_hit dispatched dirtied`: the layout-engine counters
  (`LayoutComputed`, `LayoutMeasured`, `LayoutCacheHit`, `LayoutDispatched`, `LayoutNodesDirtied`;
  see [`perf_counters.hpp`](../../include/tessera/ui/perf_counters.hpp)) moved by one call. Slice 7
  renamed the columns from `laid measured cached_layout cached_measure dirtied` in the same PR that
  renamed the counters: `laid -> computed`, `measured -> measured`,
  `cached_layout -> cache_hit`, `cached_measure -> dispatched` (the dispatcher is called once per
  visited node; the old measure-cache hit answered a call before the dispatcher, so the number
  moves). The baseline file is regenerated with those meanings; the before values are in the
  table's history and the ADR history. Names are `<group>.<case>.cold` (a from-scratch layout of
  frame 0), `<group>.<case>.update<n>` (the `n`th `layout_update`),
  `sequence.<family>.<seed>` (the sum over a whole edit sequence) and the list scenarios below.
- `ledger <name> <value>`: `layout_node_bytes` (the size of one layout node, 832: the ADR-143
  section 5 item 6 budget of 448+64+320 for the node and its links) and, for each list scenario, the
  live and peak live layout nodes the retained tree holds after the first layout. Slice 7 replaced
  the old engine's node-bytes row (448) with this and re-recorded the live counts from the context tree.
- The **list scenarios** are the 3,000-row list of ADR-123/125 (rows of three text cells), plain and
  with every row inside a `display: contents` host. Passes: `first`, `steady` (a clean frame),
  `edit3_text`, `resize3`, `insert2`, `remove2` and `reverse`. They are the numbers behind "no pass
  over untouched children of a 3,000-row list for 3 changed rows" and "a clean frame runs nothing"
  (ADR-143 section 6.1): for example `steady` is 0 computed and 0 measured, and `edit3_text` is 12
  and 12 for 12,000 nodes.

**Comparison rule.** A run fails when `computed` or `measured` is larger than the recorded value,
when a ledger value is larger, when an entry is missing, or when a recorded entry is no longer
produced. The cache-hit and dirtied columns are recorded but informational. "At most" is deliberate:
it makes the file a regression detector that cannot flake on a platform that does less work; an
engine that does less is welcome and regenerates the file in the PR that improves it. Slice 7
renamed the four columns to the per-context counters (`LayoutComputed`, `LayoutMeasured`,
`LayoutCacheHit`, `LayoutDispatched`) and regenerated the file in the same PR, because the meaning
of the measure column moved with the engine: the old engine's `measured` counted old engine measure
callbacks on nodes it laid out inside a grid or table engine, and the new `measured` counts every
`ComputeSize` dispatch, so a sequence's total moves even when the total work does not. The
regenerated numbers and the old ones are in the PR description; a per-case raise in `computed` is a
regression and was not accepted.

**Not recorded here.** The wall-clock medians of `cpu_benchmark` (#241) on the two build machines, the
`tests/golden/memory` ledgers, the cache-line probe of `node_ledger_probe` and the GPU/lavapipe
goldens are existing gates that the parity gate reads where they already live; this slice adds none
of them. The harness prints the elapsed milliseconds of each phase for the person running it and
never asserts on them.

### Edges the corpus avoids

the old engine's shrink arithmetic (`childBasis + remainingFreeSpace / totalShrinkScaled * scaledFactor`) is
sensitive to the last float bit, and a case that lands exactly on a boundary can differ between
compilers (found in CI on Linux against the MSVC snapshots): a flex item shrunk to exactly zero width
(`row_shrink_overflow` was 0 wide on MSVC, 200 on Linux) and a text item shrunk to exactly a whole
number of stub advances (`text_in_flex_row_grow_stub` wrapped to a different line count). The cases now
shrink to 60 px and to about 112 px at 15 px type, away from any boundary. When adding a case, keep
shrink and wrap results off exact boundaries; the cause in the engine or in the old engine is not established,
and parity with it on a boundary case is not meaningful for the rewrite.

## 6. Running and regenerating

```powershell
cmake --preset vs2026
cmake --build --preset vs2026-release --target layout_parity_tests
ctest --preset vs2026-release -R layout_parity
```

```text
layout_parity_tests --snapshots tests/golden/layout \
                    --baseline  tests/golden/perf/layout_parity_baseline.txt \
                    --font      tests/fixtures/fonts/NotoSans-Regular.ttf [--update]
```

ctest passes the first three arguments. `--update` rewrites the snapshots and the baseline from the
engine in the build and exits 0; run it only when the layout output is meant to change (an approved
delta, or an engine change that does less work), and review the diff of `tests/golden/layout` and
`tests/golden/perf/layout_parity_baseline.txt` in the same PR. Use a Release build: a Debug
MSVC build of this tree stops in `tessera_scene` on the node-slot static assertion ("every slot fits
one cache line"), before it reaches layout.

## 7. How later slices use it

The harness talks to a `Driver` (`parity_driver.hpp`): `layout`, `update` and `subtree`, made by a
`DriverFactory` that builds a fresh engine per call. Today one factory exists, the current engine.

- Slices 3 to 6 add a factory for the new contexts and run the same groups: the flex, block, grid and
  table snapshots must be equal, the differential test compares against a old-engine-direct factory, and
  the harness's retained-versus-scratch check and edit scripts apply unchanged.
- Slice 7 swaps the engine behind `LayoutEngine`; the parity gate's items 1, 3, 4 and 6 for layout
  read the snapshots. The owner accepted one re-recorded case (D4): `contents_in_block_and_grid`
  now carries the flattened grid `display: contents` result (host 0x0, the two children the grid
  items); no other case changed and `absolute_child_D2` stays excluded as before. The visit columns are renamed and re-recorded in the same PR because
  their meaning moved with the engine (section 5); the ledger name changed from `old node bytes`
  to `layout_node_bytes`.
- A snapshot in a later slice's diff is a stop for the owner, exactly as a golden is
  ([ADR-143 section 5](../../decisions/ADR-143-layout-formatting-contexts.md#5-the-parity-gate), item 1).

The support code is a library (`tessera_layout_parity`) so each later test executable links it rather
than listing its sources (`scripts/check_duplicate_sources.py`).
