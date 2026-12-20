# Performance findings: hot-path measurements and fixes

Status: measured findings, not a spec. The rules live in [performance.md](performance.md); the
12 000-node benchmark and its budget file are in [performance-cpu-benchmark.md](performance-cpu-benchmark.md);
the Qt comparison harness is in [benchmark-vs-qt.md](benchmark-vs-qt.md). This note records one
profiling pass (2026-11-29): the method, a ranked hotspot report, the fixes that landed with their
before/after numbers, and what is left as filed issues.

## 1. Machines and tools

| Short name | Machine | Build |
|---|---|---|
| **W** | Windows 11, Ryzen 9 9600X (desktop), RTX 4060, MSVC (Visual Studio 2026) | `vs2026` preset, Release, static runtime |
| **L** | thnak-server, 28 logical cores, GCC 15, lavapipe, xvfb | `ci` preset (Release) plus `-g -fno-omit-frame-pointer` |

All numbers are medians of the stated runs on one machine, before and after on the same machine, same
scene, back to back. The Linux box is shared, so a run-to-run spread of 10 to 20 percent is normal
there; Windows is steadier. Nothing here is a ranking of machines.

Tools used, all in the repository:

- `tessera_benchmark` (`tests/benchmarks/cpu`): the budget run (`cpu_benchmark`), `--stage-profile`
  (per stage, per scene), `--profile N` (the steady one-text-change frame in a loop, for a sampler).
- `tools/bench/tessera/{hello,list1000}` with `--bench-out`/`--frames`/`--vsync 0`: time to first frame and
  frame-time percentiles, same JSON schema as the Qt twins ([tools/bench/README.md](../../tools/bench/README.md)).
- `tools/bench/sample_process.py` (no-admin RSS/CPU sampler on Windows) and the new
  [`tools/bench/linux_sampler`](../../tools/bench/linux_sampler/sampler.c): an `LD_PRELOAD` SIGPROF
  sampler plus `report.py` (addr2line, inlining expanded, self and inclusive percent, `--under` and
  `--callers` filters). It exists because the box has `kernel.perf_event_paranoid=4` (no `perf`), and no
  valgrind or gdb. Build the target with `-g -fno-omit-frame-pointer`; GCC 15 hits an internal compiler
  error in `fwprop2` for a few translation units with `-g -O3`, so compile those without `-g`.
- [`tools/bench/linux_heap`](../../tools/bench/linux_heap/heap.c): the memory counterpart, an `LD_PRELOAD`
  malloc hook that attributes live and peak heap to call stacks (section 3.4c), with its own `report.py`.
- `ctest` per-test times (the log of a full `ctest --preset ci -j8`) for the suite hot spots.

Method: profile steady state first (the cold first frame is a different cost), trust percentages and not
absolutes, read the self column together with the inclusive one (libc time is charged to the nearest
caller in the executable), and confirm a suspected hotspot by an experiment (change the input size, or
count what the code does) before fixing it.

## 2. Ranked hotspot report

Percentages are of the sampled CPU time of the workload named, machine L, before any fix.

| # | Workload | Function (inclusive) | % | Why it is slow | Status |
|---|---|---|---|---|---|
| 1 | list1000 scroll (3000 nodes, 8 px/frame) | `paint_scene` over all 3002 nodes | 88 | The window's presented frame never set `PaintContext::cull`, so every frame resolved the style of and painted all 1000 rows (3002 nodes, 1000 text runs, a HarfBuzz shape each) when 16 are visible. Frame time was linear in total rows (1.3 ms at 60 rows, 4.8 at 250, 22.7 at 1000). | **fixed** (section 3.1) |
| 2 | one-text-change frame, 12 000 nodes | `has_stray_table_part` (anonymous-table pre-scan) | 55 | A whole-tree walk on every layout that did up to five string-keyed `display` lookups per node, leaves included. | **fixed** (3.2) |
| 3 | cold first frame, 12 000 nodes | `layout_digest` | 22 | A binary search of an 85-name table, one full string compare per step, for each of the ~100 effective properties of every distinct style. | **fixed** (3.3) |
| 4 | cold first frame | `is_inherited_property` | 10 | A binary search with string compares, asked of every property of every parent in `compute_style`. | **fixed** (3.4) |
| 5 | cold first frame | string-keyed style resolve (`CascadeTable` is a `std::map<std::string,...>`, `ComputedStyle::lower_bound`, merged-view iterator) | ~25 | Names are compared as strings everywhere; allocation per property per node. | mostly harvested (PropertyId migration done in paint/layout/text; residual `CascadeTable` map + animation bridge, ~2–3% of cold frame), [#1258](https://github.com/thnak/Tessera/issues/1258) — re-verified 2026-12-12, see `performance-audit-2026-12.md` §2 |
| 6 | steady one-text frame, after fix 2 | `collect_retained_boxes`, `boxes_follow_tree`, `apply_node`, the old engine `layoutAbsoluteDescendants`/`cloneChildrenIfNeeded` | ~60 together | Whole-tree walks per layout: the box list of all 12 000 nodes is rebuilt, copied and re-applied for a one-node change; the old engine re-walks every descendant of each re-laid-out container. | box-walk half fixed (3.4i); sibling revisit narrowed to outside the old engine's patch-14 conditions, [#1259](https://github.com/thnak/Tessera/issues/1259) — re-verified 2026-12-12 |
| 7 | list1000 paint (per painted node) | `uniform_radius`, `length_value`, `paint_text_lines` (HarfBuzz) | ~35 | Paint reads its inputs from the computed style by name, per node per frame (four radius lookups, three callers); text is reshaped when a node repaints. | fixed for layout and advance (3.4j), [#1260](https://github.com/thnak/Tessera/issues/1260) |
| 8 | `cascade` unit test (3.1 s of a 25 s suite) | `ComputedStyle::erase` | 75 | `resolve_variables` erases one entry at a time from a vector: quadratic for the 20 000-custom-property stress case. Not a frame cost. | **fixed** (`erase_all` batch sweep, commit `6a26b4b05`; cascade suite 37.4 s → 1.6 s), [#1261](https://github.com/thnak/Tessera/issues/1261) closed |

Not hotspots, measured and ruled out:

- **Compiler pipeline.** `tessera_codegen` on `samples/notes` (14 KB of TSX, 49 generated files) takes about
  35 ms of work on W (80 ms wall as measured through a shell; the same shell spends 45 ms on `true` and 65 ms
  on `tessera_codegen --help`). Process start dominates. The gallery needs its CMake-staged inputs, so it
  was not timed separately.
- **Test suite.** The whole `ctest --preset ci -j8` (1090 tests) runs in 25 s on L. Top times in seconds:
  stream_dashboard_golden 13.2, chart_line_golden 5.8, cpu_benchmark 5.2, cpu_stage_profile 4.6,
  source_format 4.4, live_capsule_golden 4.3, alloc_budget 4.1, codegen_base_missing_member_fails 3.6,
  cascade 3.1 (row 8), add_ons_cmake 3.0, then a tail of 2.2 to 2.6 s tests (codegen compile-failure
  tests, generated_ui_memory, chart_area_golden). The goldens are lavapipe rasterization and the
  codegen tests compile generated C++ on purpose; none is a sleep or an oversized loop, so none was
  changed. `stylesheet_startup_benchmark` is disabled by its own label.
- **Idle.** Not re-measured here; static-UI idle (zero presents) is covered by the existing window tests.

## 3. Fixes, with numbers

### 3.1 The window path painted everything (issue #1142)

`WindowHost` builds its own `PaintContext` for the presented frame (`src/app/window_frame.cpp`) and never
set `cull`, while the frame pipeline's redraw path (and the benchmark) did, so the culling designed in
#487, #257 and #735 was off in the one path users run. The fix sets `context.cull` to the window in logical
coordinates when `runtime.cullDraws` is true (the default). Pixels do not change: the cull only skips nodes
that cannot reach the target.

| `tessera_bench_list1000` (W, RTX 4060, 300 frames, `--vsync 0`) | Before | After |
|---|---|---|
| frame_ms mean / p95 | 19.4 to 23.4 / 20.2 to 31.0 | 0.52 to 0.58 / 0.61 to 0.78 |
| nodes painted per frame (of 3002) | 3002, 1000 text runs | 48, 15 text runs (986 subtrees culled) |
| time to first frame since main | 216 to 229 ms | unchanged |

Guard: `tests/gpu/app_window_cull_tests.cpp` (CTest `app_window_cull`) presents a 400-row list in a
320x200 window and asserts the painted node count stays at a few dozen and that `cullDraws=false` still
paints all of them. `WindowFrameStats` gained `painted_nodes` and `culled_subtrees`, and
`AppHost::paint_scene` now returns the `PaintStats` it used to discard. `hello` is unaffected (0.2 ms a
frame).

### 3.2 The anonymous-table pre-scan (`src/ui/layout/anonymous_table.cpp`)

`LayoutEngine::layout` asks `has_stray_table_part(root)` before every layout. It walks the entire input
tree, and for each node evaluated `wraps_table_parts` (four `display` lookups, each a binary search plus a
registry-default probe) before looking at the children. A leaf has nothing to wrap. The fix tests
`children.empty()` first and reads `display` once per container. Behaviour is identical (same predicate,
cheaper evaluation order); the anonymous-table tests are unchanged.

### 3.3 `layout_digest` (`src/ui/style/computed/layout_digest.cpp`)

The digest folds the layout-affecting properties of the effective style, which is sorted by name, as is
the 85-name table. A forward cursor over the table replaces a binary search per property. The hashed
bytes, and so the digest values, are unchanged.

### 3.4 `is_inherited_property` (`src/ui/style/properties/cascade.cpp`)

A 26-entry first-letter index into the sorted inherited-name table replaces the binary search; the
`--` custom-property and `font-` prefix rules are kept as they were. `tests/unit/style_hot_path_tests.cpp` (CTest `style_hot_path`) is a
truth table (every registered name, the prefixes, and near misses on both sides) and two checks that the
digest still moves for the first and last layout property and ignores paint-only ones and insertion order.

### 3.4b Follow-up pass (2026-11-30): the pre-scan answered from the signature, the old engine's absolute walk

Profile of the steady one-text frame on L after the first pass (`--profile 2500`, mean 1.742 ms), then two
changes, each measured on its own with `ctest -j8` green (1092 tests):

| Change | Mean ms | Step |
|---|---|---|
| start (after #1262) | 1.742 | |
| `has_stray_table_part` read from the subtree signature | 1.385 | -20 percent |
| the old engine: cached "no absolute descendant" | 1.014 | -27 percent |

1. **Signature bits.** `LayoutSignatureBuilder` folds two facts into the low bits of every subtree
   signature (a stray table part below, the node is itself a `table-*` part). `has_stray_table_part`
   reads the root's bit when the tree is signed, so a steady frame no longer walks 12 000 nodes for it
   (it was about 15 percent of the frame). An unsigned tree still walks. `layout_signature_tests` lays a
   signed and an unsigned copy out and compares the boxes.
2. **the old engine step 11.** The root (depth 1) is always a containing block, so `layoutAbsoluteDescendants`
   walked every static descendant, cloning each node's children, to find absolutely positioned boxes
   that a scene without any never has. A local patch (third in
   [dependencies.md](../specs/dependencies.md)) caches "no absolute below" on a clean node and clears it
   in `Node::setDirty(true)`, which every style or child edit reaches. It rests on the invariant the old engine's own
   layout cache rests on (a clean node has a clean subtree). `layout_absolute_cache` turns a
   deep node absolute and back and adds and removes an absolute child below cleared nodes, comparing a
   warm engine with a fresh one; it fails when the clearing line is removed.

Tried and dropped: reusing the scheduler's box buffer across layouts (`layout_into`) was 2 percent
(1.385 to 1.362 ms), not worth a public API.

What the profile shows now (same loop): `apply_node` 12 percent, `collect_retained_boxes` 11,
`boxes_follow_tree` 5, the box vector copies about 7, the old engine `cloneChildrenIfNeeded` and per-child
`display`/`hasNewLayout` reads for the 2 313-child `records` container the rest. #1259 stays the next
lever.

### 3.4c Memory: computed styles shared by content (2026-11-30)

The CPU numbers above hide the memory cost. A heap profile of `tessera_benchmark --profile 3` on L
(an `LD_PRELOAD` malloc hook that records the call stack of every live block; `backtrace()` unwinder,
about 5x slower than the plain run) put the **peak live heap at 95 MB** for 12 000 nodes, and of it:

| Owner | Peak MB | Notes |
|---|---|---|
| `compute_style` (one `ComputedStyle` per node) | 52 | ~225 000 blocks, about 19 per node; average block 441 B |
| `RetainedNode` / old engine nodes (`sync_node`) | 14 | 776 B per node |
| `PaintData` of the text nodes | 5 | 528 B each, 9 595 nodes |
| `ui::Node` | 3.8 | 320 B each |
| virtual list range tables | 3.8 | two blocks of 1.4 MB |
| scene style tree entries | 2.3 | `std::deque` of 384 B entries |
| text-fit and measure scratch | 4.5 | 125 B blocks, one per text node |
| `LayoutResult` boxes | 1.7 | 576 000 B, one 48 B box per node |

Siblings of one class under one parent resolve to the same delta (9 250 `records-cell`, 2 313
`records-row`), yet each node owned its own copy. `StyleInterner`
([style_interner.hpp](../../include/tessera/ui/style/properties/style_interner.hpp)) is a table of weak references
keyed by a hash of the delta and the defaults pointer; `CompiledStyleSheet::compute` routes its result
through it, so an equal style reuses the earlier storage. `ComputedStyle` is copy-on-write, so a later
mutation clones and no reader sees the sharing. The table never keeps a style alive, verifies equality
on every hit (a style its sole holder mutated in place costs a missed share, not a wrong one) and
sweeps expired entries when it doubles. Sharing also lets the per-storage caches (`layout_digest`,
`equals` by pointer) hit across siblings.

| Metric (L, 12 000 nodes) | Before | After |
|---|---|---|
| peak RSS of `tessera_benchmark --profile 20` | 104 MB | 51 MB |
| first style + layout (median of 7) | 363 ms | 281 ms |
| one-text-change frame (`--profile` mean) | 1.014 ms | 1.03 ms (unchanged) |

`style_interner` pins sharing, copy-on-write, the in-place-mutation case and the sweep.

### 3.4d Inheriting from the parent's delta (2026-11-30)

A cold-frame sample (`tessera_benchmark` with the budget file, resolve-styles stacks) put a quarter of the
style pass in `ComputedStyle::Properties::const_iterator::advance()` (the merged delta-and-defaults view,
a string compare per step) and `is_inherited_property`: `compute_style` copied every inherited entry of
the parent's *effective* style (about 100 entries walked, a dozen kept) into the child, defaults included.
A property the parent left at its default is not in its delta, and the child, computed against the same
defaults, starts at that same default, so `compute_style` now walks `parent->delta()` only. The effective
style is unchanged (`style_hot_path` compares every effective parent property with the child's) and each
node's delta no longer carries the inherited defaults.

| Metric (L, 12 000 nodes, median of 7) | Before 3.4c | After 3.4c | After 3.4d |
|---|---|---|---|
| first style + layout | 363 ms | 281 ms | 181 ms |
| layout + paint, one text | 3.41 ms | 2.60 ms | 2.49 ms |
| layout + paint, one size | 1.83 ms | 1.66 ms | 1.48 ms |

### 3.4e One style application per distinct style per pass (2026-11-30)

With equal styles sharing storage (3.4c), `sync_node` still ran `apply_node_style` for every new node:
about 40 longhand parses into the old engine, `text_style_from`, four padding reads and the derived flags, the same
work for each of 9 250 identical cells (`apply_style` was 22 percent of a cold run's samples, and every
frame of a live resize pays it for every node, because a viewport change clears the digests). The
result is a function of the style's content, the parent fill and the viewport, so each pass keeps a
memo keyed by the style's storage identity and the parent fill: the first application is snapshotted
(its the old engine style on a side node, plus the facts) and a sibling copies it with `YGNodeCopyStyle`. The memo
is cleared at the start of every pass (the viewport may have moved) and capped at 512 entries, so a
scene of all-distinct styles pays one side node per application at most for the first 512 and nothing
after. `layout_style_template` shares styles across 120 siblings and three viewports, compares every
pass with `layout_cold` and requires the hits.

| Metric (L, 12 000 nodes, median of 7) | Start of day | After 3.4d | After 3.4e |
|---|---|---|---|
| first style + layout | 363 ms | 181 ms | 97 ms |
| peak RSS (`--profile 20`) | 104 MB | 51 MB | 51 MB |
| one-text-change frame (`--profile` mean) | 1.74 ms | 1.01 ms | 1.02 ms |

### 3.4f Windows check of the same changes

Same PC (Ryzen 9 9600X, MSVC 14.52, Release, `ninja-msvc-rel`), `main` at dd26b9ff against this branch,
three alternating runs of the budget file, medians:

| Metric (W, 12 000 nodes) | `main` | branch |
|---|---|---|
| first style + layout | 485 ms | 138 ms |
| layout + paint, one text | 7.1 ms | 5.1 ms |
| layout + paint, one size | 4.4 ms | 2.5 ms |

The MSVC build is warnings-as-errors clean and `style_interner`, `style_hot_path`, `cascade`,
`layout_signature`, `layout_retained`, `layout_style_template` and `layout_absolute_cache` pass. The
absolute numbers differ from the table in 3.5 (another day, another load); only the pairs above ran
back to back. `--stage-profile` shows the text-edit frame is now split between layout (2.0 ms) and the
paint pass (2.2 ms on W, 1.3 ms on L), where per-node style reads by name are the cost (#1260).

### 3.4g Matched-style memo, paint matrix, name hash, no result copy (2026-11-30)

Second pass over the same 12 000-node scene (L, GCC, `--stage-profile --runs 7`, `--profile 3000` loop).
Numbers are before and after each change on the same box:

| Change | Metric | Before | After |
|---|---|---|---|
| `MatchedStyleMemo` in `CompiledStyleSheet::compute` | cold first-frame style | 31.5 ms | 18.9 ms |
| compose the world matrix from the parent's painted scope | cold first-frame paint | 9.4 ms | 7.1 ms |
| `hash_name` eight bytes per step, no border colours without a border, one lookup per radius | unculled full paint | 99.7 ms | ~83 ms |
| scheduler's result read in place (no 670 KB box copy), read model sorts only if unsorted | steady one-text frame | 1.03 ms | 0.94 ms |

**Matched-style memo.** A computed style is a function of the parent style, the matched rules with
their specificity, and the environment. `compute` keys on the parent's storage identity (equal styles
share storage, 3.4c) and the matched rule list, so siblings of one class skip the cascade table and the
merge. Cleared by `append_sheet` and `set_environment`; a copied sheet starts empty because the key is
this sheet's rule indices. Entries hold their parent style so a freed storage address cannot alias; the
table is capped at 4096 entries. This is the answer to #1258 that did not need property ids: the cold
style stage was 2.6 us per node of rebuilding an identical `std::map`, and the profile after the memo is
flat (matching, string copies in the interner hash), so an id-indexed cascade would now buy little.

**World matrix.** `paint_node_body` called `Node::world_transform()` for every node, which multiplies up
the parent chain: O(depth) `Mat3` products per node and 12 percent of the paint samples. The parent's
scope already holds its content-space matrix; the child composes from it in the same multiplication order
(`parent_world * T(-scroll) * (T(bounds) * placement)`), so the matrix is bit-identical. The shortcut only
applies when the scope's owner is the node's real parent, so an overlay or a layer root keeps the
authoritative path.

**What is still the steady frame.** `collect_retained_boxes`, `apply_node`, `boxes_follow_tree` and the
the old engine `hasNewLayout` reads are about 60 percent of 0.94 ms. Removing them needs an incremental box
contract (changed ranges plus a per-node applied epoch), which is #1259 and changes `LayoutResult`.

### 3.4h Parsed fields per shared style, smaller per-node structures (2026-11-30)

Measured on the GCC box, 12 000 nodes, after the interner and the memo (3.4c, 3.4g). A CPU profile of
the unculled paint (every node painted) put 70 percent of its samples in style-pure parsing:
`text_style_from` 20, `uniform_radius` 12, `border_widths` 5, `corner_clip`, `current_color`, the padding
reads and `opacity_value` the rest. The same few dozen shared styles were parsed 12 000 times.

- `ComputedStyle::derived<T>(slot, build)` keeps a value built from the style alone next to the shared
  storage (one lazily allocated block, which also holds the layout digest, so an unasked style still
  costs one pointer and `computed_style_one_property_bytes` stays at 128). A mutation or
  `attach_defaults` drops it; copies share it. The paint pass reads `ParsedPaintStyle` (current colour,
  opacity, background, radii, border widths and colours, padding, overflow clip) and
  `text_style_from` is cached the same way, so the layout measure benefits too. Unculled paint 76 to
  30 ms, cold first-frame paint 6.8 to 5.6 ms.
- `PaintData` 520 to 232 bytes: the gradient (about 200 bytes) and the caret/selection decoration
  (about 110) are `BoxedOptional`, a pointer-sized optional with the same call sites and deep-copy
  value semantics. A text node's payload allocation 528 to 240 bytes (`sizeof_paint_data`,
  `paint_slot_bytes` tightened).
- old engine node 776 to 448 bytes (fourth local patch): `LayoutResults` held 16 cached measurements
  inline, 384 bytes. Two stay inline and the rest are one lazy block, so a leaf (measured under one
  or two constraints) never allocates it while the container that cycles ten constraints still gets
  the 16-slot cache the earlier patch bought.
- `TextMeasureCache` stored each key twice (list node and map key) and copied the text on every
  lookup, hit or miss. The index now holds iterators into the entry list and is searched with a view.
- Result: heap peak of the 12k-node scene 76.1 to 67.0 MB (the first half of the pass is 3.4c), the
  steady one-text frame 0.94 to 0.92 ms (unchanged within noise), cold first frame about 90 ms.

Not done: the scene `Node` stays at 320 bytes. Its budget is exact and every field was already
packed by earlier passes (`sizeof_node`), so a smaller node needs a field moved behind a lazy block,
which no profile has asked for. The cold first frame is now 66 ms of the old engine (`StyleLength::points`,
`getLength` and `unpackInlineInteger` are 35 percent of it): that is the next target, ahead of
paint.

### 3.4i Incremental box update (2026-11-30, #1259)

After 3.4h the steady one-text frame (0.92 ms) was 60 percent whole-tree walks: `collect_retained_boxes`
read and rebuilt the box of all 12 000 nodes, `boxes_follow_tree` and `apply_node` walked them again,
and the scheduler moved the whole vector. One text edit changes a handful of boxes.

- **the old engine's patch five** (`Node::descendantTouched`): raising `hasNewLayout` also marks the node's owners
  (stopping at the first one already marked, so revisiting 2 313 siblings pays one walk up). The box
  walk clears the flag after a node's children, so a clear flag means "nothing below was laid out".
- **`LayoutEngine::layout_update(result, ...)`** keeps the result alive and rewrites only the boxes of
  nodes that were laid out again or moved; a node that is clean and has not moved skips its subtree.
  Each retained node remembers where its boxes sit (`first_box`, `box_count`). The result lists what
  changed (`changed`), the size of every box's subtree (`subtree_boxes`) and whether everything must
  be treated as changed (`changed_all`). It falls back to a whole new result when the retained
  tree's shape changed (a `structure_epoch` bumped by node creation, removal, reorder or a change of
  how a node is measured), a grid container was laid out or moved, the text cache was invalidated (a
  fit fact can change with no old engine node touched), or the result is not the one this tree wrote
  (`token`). Anonymous table wrapping drops boxes after the walk, so it never patches.
- **`apply_layout_changes`** walks only the scene paths that lead to a changed box, steps over clean
  subtrees with `subtree_boxes`, checks the node id at every node it writes and consumes every entry
  of `changed`; any mismatch redoes a full `apply_layout`. The caller passes `base_valid`: same
  root, same `scene_structure_epoch`, and the result it applied last time (AppHost and the benchmark
  driver do; everything else keeps calling `apply_layout`). `applied` counts boxes written.
- A style or text edit that leaves the old engine's own style equal would not touch the node, yet its text-fit
  fact is stale: `invalidate_fit` raises hasNewLayout for exactly that.
- `layout_incremental_tests` replays 400 random edits (text, sizes, padding, display, nodes added,
  removed and reordered, viewport) and compares the scene to a fresh engine plus a full apply after
  every one. It also requires that the incremental path actually ran in a quarter of the steps.

Linux, GCC, 12 000 nodes: steady one-text frame 0.92 to 0.27 ms; its layout stage 0.86 to 0.22 ms. The
cold frame is unchanged (the first result is a full walk).

Limits: a node whose bounds something other than layout rewrites between frames (a virtual-list window
sets the bounds of its realized items) keeps that value until its box changes, where a full apply used
to overwrite it every frame; those writers run after the apply.

### 3.4j Shaped text across repaints and the CPU caches (2026-11-30, #1260)

**Shaped text.** The CPU benchmark runs on the text stub, so it never showed that repainting text with
a real face reshapes every word. `tests/benchmarks/cpu/text_paint_probe <font.ttf> [nodes] [rounds]`
paints N unchanged one-line text nodes with `FontPaintTextMetrics` (HarfBuzz) and prints the first and
the repeat paint. Before: 11.6 us per node on a repeat paint, 88 percent of it HarfBuzz under
`FontPaintTextMetrics::layout`. `FontPaintTextMetrics` now keeps a bounded LRU of layouts (4 096
entries) and of advances (8 192), keyed by text, every style field that changes a line (the key is
`text/text_cache_key.hpp`, shared with `TextMeasureCache` so the two cannot drift) and the
constraints. The caches belong to the source because the faces they answer for do: nothing to
invalidate, and the window, capture and codegen paths all get them without wiring. After: 1.4 us per
node (8x); the first paint is unchanged. Measured retained heap: 0.34 MB per 1 000 distinct runs, 1.3 MB at the layout
capacity (a layout entry is the key, a `TextLayout` and two index nodes). A repaint of more distinct runs than the capacity gets no
hits (9 000 runs: 10.9 us per node, the uncached cost), the same as any LRU scanned in order; culling
keeps a window far below it. `weighted_shaper_tests` checks a cached answer
equals a cold one across weight, size, letter and word spacing, indent, transform and width, and after
eviction. The glyph shaping the sink does per drawn run (`Batched2DSink`) is not covered; it needs a
device and is the next candidate.

**CPU caches (L1, L2, LLC).** Measured two ways. The box is bare metal (Xeon E5-2680 v4, Broadwell, 14
cores, 32 KB L1d and L1i, 256 KB L2 per core, 35 MB LLC); `perf_event_paranoid=4` only blocks an unprivileged
user, so the counters below come from `sudo perf stat` / `perf record`. (An earlier draft of this note
called the box a VM; that was wrong.) Cachegrind (valgrind 3.26, installed without root) was used first and
agrees on the shape; it models neither L2 nor TLB.

| Hardware counters | steady one-text frame (x2500) | `--stage-profile` x5 | text probe, repeat paints |
|---|---|---|---|
| IPC | 2.29 | 2.23 | 2.07 |
| L1d miss rate | 1.58 percent | 2.69 percent | 1.03 percent |
| L1i misses | 16.9 M (6.7 K per frame) | 22.1 M | 2.5 M |
| LLC miss, of LLC loads | 77 K of 5.5 M (1.4 percent) | 858 K of 17 M (5.1 percent) | 21 K of 975 K |
| dTLB misses | 320 K | 2.4 M | 13 K |
| Branch miss rate | 0.23 percent | 0.21 percent | 0.05 percent |

Cachegrind, before and after `add_child` (`--stage-profile --runs 1`): instructions 3.746 G to 3.690 G,
L1d read misses 22.95 M to 11.27 M (2.1 to 1.2 percent), LLC data misses unchanged at 0.2 percent.

- Half of the simulated L1d misses were one function: `Node::add_child` re-derived the parent's
  `subtree_dirty_` from every child after each add, so building a wide container was one pass over its
  children per child (quadratic; 10.6 M misses for 12 000 nodes). A new child can only raise the summary,
  so `add_child` and `insert_child` now OR its bits into the node and the ancestors that lack them
  (`absorb_child_dirty`); `remove_child` and the clear paths still re-derive, because they can lower it.
- The LLC is not the problem: the steady frame misses it 1.4 percent of the time, and the cold frames' misses
  are first touch of freshly allocated memory (the scene, styles and old engine tree fit in 35 MB).
- **Instruction cache is the largest cache cost.** In the steady frame `perf record` puts 33 percent of all
  L1i misses in `StyleValuePool::getLength` (343 bytes, called from every the old engine length read, spread across
  its whole body), then `calculateLayoutImpl` 6.7, `resolvedMaxDimension` 6.3, `boundAxis` 4.7. A small
  function that misses everywhere is evicted between uses: the old engine's hot code (`calculateLayoutImpl` 17 KB,
  `calculateFlexLine` 8 KB, `resolvedMaxDimension` 3.3 KB, `boundAxis` 2.6 KB, plus Tessera's) does not fit in
  32 KB. Levers not taken here: an always-inline fast path for the inline-integer length, fewer length reads
  per node (2.5 visits per node, 3.4h), and profile-guided hot/cold layout in the release build.
- L1d misses are spread thin: `getLength` 7.0 percent, `paint_node_body` 4.0, `TextMeasureCache::measure` 3.6,
  the style-sync memo table 2.2, `paint_gradient` 2.2.
- **dTLB** (4 KB pages, 64-entry L1 dTLB): `calculateFlexLine` 7.7 percent, `Node::cloneChildrenIfNeeded` 7.5,
  the `LayoutableChildren` iterator 7.0, `cleanupContentsNodesRecursively` 6.4 and
  `ItemGeometry::set_count` plus `clear_measurements` 10.0 (a whole-array reset per layout of a virtual
  list). These walk many nodes, 448 bytes apart, so each visit is a new page; huge pages for the node arena or
  a denser node would help, and `ItemGeometry` should not touch every element in a steady frame.

### 3.4k Instruction cache, TLB and node size (2026-11-30, #1258)

Measured with hardware counters (3.4j): after 3.4i the largest cache costs of a steady frame were the
L1 instruction cache (33 percent of its misses in `StyleValuePool::getLength`) and the data TLB (the old engine's
walks over nodes 448 bytes apart). Changes, each measured on the 12 000-node scene (Linux GCC, bare
metal Xeon E5-2680 v4):

- **the old engine length reads (patch six).** `getLength` was a 343-byte out-of-line function called from about
  thirty sites. The inline-integer case (a defined point or percent packed in the handle, undefined,
  auto) is now inlined with no `isinf` checks (the value is an integer of at most 2047); the indexed
  value stays one out-of-line function.
- **Node size (patch seven).** `LayoutResults` 192 to 168 bytes (the four one-byte fields share a slot,
  `CachedMeasurement` 24 to 20 because `SizingMode` is one byte), `lineIndex_` and
  `contentsChildrenCount_` 32-bit: an old engine node is 448 to 416 bytes. Style (144) and the scene `Node`
  (320, already packed) are not touched; the scene node would need its cold members moved to a lazily
  allocated block.
- **Node arena (patch eight).** `Node::operator new` takes slots from chunks: three of 64 KB, then 2 MB
  chunks aligned to 2 MB and advised as huge pages on Linux. 12 000 nodes now sit in three 2 MB pages
  (`AnonHugePages` 6 144 kB) instead of about 1 200 4 KB pages. Freed slots are reused and an empty chunk
  is returned (the last is kept). `the old arena tests` covers slots, reuse and release.
- **`VirtualRange::sync`.** `ItemGeometry::reset(count)` is `set_count` plus `clear_measurements` in one
  pass and one tree rebuild; a data change rebuilt the Fenwick tree twice.
- **By-name style reads (#1258).** `ComputedStyle::find` was 10 percent of all instructions of the stage
  profile (a delta search, then the registry default's hash, about 300 instructions a call; 1.15 M calls
  for 12 000 nodes). The biggest callers read style-pure facts once per node: the interaction sync
  (pointer-events, user-select, cursor, visibility) and, in paint, the shadow, text-shadow and table
  border checks. Those facts are now derived once per shared style (`DerivedSlot::Interaction`; three
  flags in `ParsedPaintStyle`). Not done: carrying property ids through the cascade and the delta (the
  issue's full proposal), the transition parse, the table role, the text-flex keyword reads and the
  scene style sync, which together are about 4 percent of instructions.

| Hardware counters | before | after |
|---|---|---|
| steady one-text frame | 0.270 ms | 0.226 ms |
| its cycles / instructions | 2.61 G / 5.97 G | 2.20 G / 5.28 G |
| its L1i misses | 16.9 M | 10.6 M |
| `--stage-profile` x5: cycles | 4.86 G | 4.24 G |
| its dTLB misses | 2.4 M | 1.1 M |
| its L1i misses | 22.1 M | 9.0 M |
| cold first frame | 87.9 ms | 75.8 ms |
| cold style / layout | 17.8 / 64.6 ms | 14.8 / 55.5 ms |

### 3.5 Results

`tessera_benchmark` budget run (12 000 nodes, null RHI, text stub, median of 7 runs after 2 warm-up):

| Metric (ms) | W before | W after | L before | L after |
|---|---|---|---|---|
| first style + layout | 259 | 224 | 548 | 420 |
| layout + paint, one text changed | 5.9 | 3.8 | 11.6 | 6.2 (5.1 best) |
| layout + paint, one container resized | 3.8 | 1.6 | 9.2 | 4.0 (2.9 best) |
| layout engine phase of the text frame | 3.7 | 1.7 | 7.9 | 3.0 (2.2 best) |
| full paint (visible part, culled) | 5.4 | 5.4 | 13.4 | 13.0 |

`--stage-profile` on L, ms: cold style 200 to 151, cold layout 340 to 268, text-edit layout 8.6 to 3.5,
container-resize layout 8.7 to 3.2. `--profile 400` loop mean on L: 9.05 to about 2.5 ms. The cold frame
is still 420 ms at 12 000 nodes; rows 5 and 6 of the report are what is left.

Regression guard: `tests/golden/perf/cpu_benchmark.txt` ratchets `max_layout_paint_text_ms` and
`max_layout_paint_container_ms` from 1800 to 100 (about 20x the slowest measurement above; the old
value was six times a 296 ms reference that no machine produces any more). That catches an order-of-
magnitude return to a per-frame full-tree style walk; it cannot see a 2x one, which is why the unit tests
above pin the behaviour and this note pins the numbers. Memory budgets did not move (one attempt to
memoise the classification on the shared style storage grew `ComputedStyle` by 8 bytes and tripped the
`computed_style_one_property_bytes` ratchet; it bought 5 percent and was dropped).


### 3.4l the old engine min/max dimensions (2026-11-30, #1258)

A `perf record` of the stage profile after 3.4k showed the old engine's `Style::compute{Left,Right,Top,Bottom}Edge`
and `resolved{Min,Max}Dimension` at about 19 percent of cycles, and the by-name style reads
(`ComputedStyle::find`, `lower_bound`, `StyleDefaults::id`) at 4 to 5 percent, down from 10 percent of
instructions. The callers of the edge walk were `boundAxis`, `calculateLayoutImpl` and
`constrainMaxSizeForMode`: a content-box node (the CSS default) computed padding and border for both
limits of every axis, then added them to a limit that was undefined. `NaN + x` is undefined, so the walk
changed nothing. `resolvedMinDimension` and `resolvedMaxDimension` now return early for an undefined
limit (patch nine; results are identical because the sum was undefined anyway).

| Linux GCC, `perf stat` | 3.4k | 3.4l |
|---|---|---|
| steady one-text frame | 0.227 ms | 0.177 ms |
| its instructions | 5.28 G | 3.76 G |
| its cycles | 2.20 G | 1.73 G |
| stage profile x5, cycles | 4.21 G | 3.65 G |
| cold layout | 55.3 ms | 41.1 ms |

Also in this pass: the transition parse, the filter and backdrop-filter parse and the `z-index` and
`transform` presence checks run once per shared style (`DerivedSlot::Transitions`, four flags in
`ParsedPaintStyle`). That moved no number a counter can see; the remaining by-name reads are the cost of
building those facts once per distinct style on the cold frame, so passing property ids through the
cascade (the rest of #1258) is expected to buy 2 to 3 percent of a cold frame and is not planned.


### 3.4m World transform without a matrix per level (2026-11-30, #1258)

After 3.4l the next self-time entry was `NodeGeometryApi::world_transform` (3.7 percent): it recursed to
the root and multiplied three 3x3 matrices per level, and the damage and paint passes ask for it once per
node. A node with no transform of its own makes the chain a sum of offsets (box origin, minus the
parent's scroll), so it now sums up to the nearest ancestor that has a transform (the `has_transform`
hint) and multiplies once there. A node that has one takes the old product (`world_transform_composed`).
`scene_world_transform` compares both against the straightforward product over 64 chains that mix
rotation, scale and scrolled ancestors.

| Linux GCC, `perf stat` | 3.4l | 3.4m |
|---|---|---|
| steady one-text frame | 0.177 ms | 0.143 ms |
| its instructions / cycles | 3.76 G / 1.73 G | 3.14 G / 1.45 G |
| stage profile x5, cycles | 3.65 G | 3.51 G |
| cold paint pass | 5.07 ms | 2.25 ms |


### 3.4n Text measure cache index and allocations (2026-11-30, #1258)

`TextMeasureCache::measure` was 3.2 percent of the stage profile, and the annotation showed pointer chasing
and prime-modulus divides, not hashing: the index was a `std::unordered_set` of list iterators, so a hit
walked bucket, hash node, iterator, entry. It is now a flat open-addressed table of (hash, iterator) with
power-of-two masking and backward-shift deletion; the entries and the exact LRU order stay in the list.
`text_measure_cache` gained a 20 000-step run against a reference LRU (hits, sizes, evictions and
invalidations all agree).

| Linux GCC | 3.4m | 3.4n |
|---|---|---|
| stage profile x5, cycles | 3.51 G | 3.42 G |
| cold layout | 41.1 ms | 39.2 ms |
| steady one-text frame | 0.143 ms | 0.143 ms (it measures nothing: retained layout) |

`malloc`/`cfree` (3 to 4 percent of the stage profile) are not a steady-frame cost: a `perf record` of the
steady loop has 44 allocator samples in about 6 000 (under 1 percent; `calculateLayoutInternal` 11,
`calculateLayoutImpl` 7, `paint_text_lines` 5). In the stage profile they are the cold frame building 12 000
nodes, caches and cache entries, plus teardown, which is the structure itself and not waste. Nothing to
change there.


### 3.4o Where the cold layout goes (2026-11-30, #1258)

Stacks under `LayoutScheduler::update`: the old engine's `getLength` and its integer unpack 15 percent, the four
`compute*Edge` walks 8 percent, `calculateLayoutInternal`/`Impl` 5 percent. A temporary counter (box only):
per cold pass 11 978 nodes and 26 243 measure entries, 9 374 nodes twice (flex-basis measure, then the flex-loop
measure at the grown size), 2 341 three times. No node is measured over and over; what is left is about 3
microseconds of ordinary flex work per node. Tried and dropped: a 9-bit "edge is set" mask per edge array in
`Style` (steady instructions 3.13 G to 3.39 G: most nodes set edges, and variable-shift bit tests cost more than
the constant compares). Reverted.

### 3.4p Selector index and the node index (2026-11-30, #1258)

`SelectorIndex::match` (9.4 percent of the cold style stage) copied every class, tag and id into a temporary
`std::string` to probe its maps; it now probes with views (instructions 7.21 G to 7.11 G). `SceneStyleTree` built a
node-to-slot hash map for all 12 000 nodes; it now keeps each slot's parent slot and builds the map on first use
(cycles 3.42 G to 3.32 G). The benchmark driver reads `view(node)` out of order, so its cold style number does not
move (14.0 to 14.5 ms is noise); the host walks with `resolve`.

### 3.4q Text shaping: one HarfBuzz buffer, cached word advances (2026-11-30, #1258)

`shape_impl` created and destroyed an `hb_buffer_t` per call, and the wrap shapes every word and the one-space gap
between words (about 37 shapes per 100-character label, nearly half of them the same space). It now resets a
thread-local buffer, and `FontPaintTextMetrics::layout` reads a raw-advance cache (apart from `advances`, whose
entries add word-spacing and text-transform). First paint of 2 000 text nodes with a real face (`text_paint_probe`,
DejaVu Sans): short text 26 to 11 ms; 100 characters from 8 repeated words 56 to 16.5 ms, allocations 123 MB to
6 MB (320 k to 36 k); 100 characters of mostly unique words 62-68 to 23-29 ms. The buffer alone cut allocations
by 90 percent but time by only 5 percent: HarfBuzz itself (`hb_ot_shape_internal`, GSUB/GPOS apply) is the rest,
so fewer shape calls was the lever. Peak +0.6 MB (the cache). Repeat paints unchanged. **Per-node allocations in the retained builds (2026-12-09, `perf-alloc-per-node`).** Linux box, `guibench --rows 1000`; allocations per interaction come from the `tools/bench/linux_heap` profile with start-up differenced out (a 10- and a 110-iteration run), times from `bench-isolated.sh --bench 30` (median of three alternating runs, `main_cpu_median_ms`). Allocations per interaction, before to after: filter 10 845 to 3 161, search 18 724 to 11 336, sort 10 516 to 3 424, page-messages 32 063 to 17 383. Main-thread CPU in ms: filter 15.5 to 14.2, search 15.0 to 13.9, sort 10.7 to 10.2, page-messages 13.9 to 12.7; the light interactions are unchanged (idle 1.18 and 1.14, hover 0.51 and 0.53, scroll 2.27 and 2.30). Where it went: (1) a retained layout node and its 320-byte aux block are one pooled slot (two allocations before) with a bounded free list, so a dropped node's slot and the capacity of its vectors are reused, and the surplus above max(2 048, live/4) is freed once per pass; (2) the style tree never reused a retired slot, so the filter retired about 1 300 slots a frame until `needs_rebuild` fired every eighth frame (12 full captures in 100 iterations, 155 k allocations in `build_node`); retired slots are now reused, a leaf no longer allocates its link block, and `reconcile_parent` keeps its two lists; (3) the keyed-list reuse index and seen-key set, the three sync memos and the layout-input reuse sets were node-based hash containers that cost an allocation per row per pass, and are now flat open-addressing tables; (4) `align_children` and `matched_rules` allocate once. Memory: resident set 185.7 MiB and bytes per node (11 870) unchanged; mallinfo heap in use 111.1 to 112.4 MiB (the 2 048-slot free-list floor is 0.8 MiB, the rest is the memo tables, 1.3 MiB each at 16 000 nodes). A first version pooled slots in 64-slot chunks and held 117 MiB at rest, because free slots scattered by parking pinned whole chunks; one allocation per slot with a bounded free list does not. `alloc_budget` (gcc lane): card-grid/layout-dirty 1 to 0 and card-grid/paint-dirty 13 to 9. **Interaction cost independent of off-screen rows (2026-12-09, `perf-scale-with-rows`, ADR-123).** Hover, menu, compare and idle no longer grow from 1000 to 3000 rows, scroll lost 85 percent of its slope; the tables, profiles and what is left are in [perf-scale-with-rows.md](perf-scale-with-rows.md). **Per-node footprint (2026-12-09, `perf-node-footprint`).** The ledger, the method and the ranked list are in [node-footprint.md](node-footprint.md). At 3 000 rows the live heap slope is about 1 640 B per node (the 11 870 B resident per node of the 1 000-row scene is 80 percent fixed cost); the largest owner was holes in the old engine node arena (393 B per node: 6 658 live nodes in ten 2 MB chunks). The arena now allocates from the lowest chunk and the retained layout tree re-creates nodes above a lower hole after parking, so the same scene keeps 2 huge chunks: heap in use 179.6 to 147.4 MiB and resident 256.4 to 240.9 MiB at 3 000 rows, the dTLB miss rate of the UI thread down 38 percent on scroll and 26 on sort at 3 000 rows (IPC +0.06 to +0.07), times unchanged.

## 4. Remaining opportunities

Filed as issues, each with the data above:

| Issue | Milestone | What |
|---|---|---|
| [#1258](https://github.com/thnak/Tessera/issues/1258) | V1-M3 | Memo (3.4g): cold style 31.5 to 18.9 ms; by-name reads of style-pure facts now derived once per shared style (3.4k): 18 to 14.8 ms. Open: property ids through the cascade and the delta (`ComputedStyle::find` was 10 percent of instructions before this slice; not re-measured). |
| [#1259](https://github.com/thnak/Tessera/issues/1259) | V1-M3 | Done for the box walk and the apply (3.4i): steady one-text frame 0.92 to 0.27 ms. layout still revisits the siblings of a dirty container (cached), which is what is left of the frame. |
| [#1260](https://github.com/thnak/Tessera/issues/1260) | V1-M3 | Paint reads style by name per node per frame; the radius, border and matrix costs are trimmed (3.4g), the by-name reads that remain are ~15 percent of an unculled paint. Parsed fields are now cached per shared style (3.4h: unculled paint 76 to 30 ms); the paint metrics source now keeps shaped layouts and advances across repaints (3.4j: 11.6 to 1.4 us per repeat-painted text node). Open: the sink's own glyph shaping per drawn run. |
| [#1261](https://github.com/thnak/Tessera/issues/1261) | V1-M1 | `resolve_variables` erases one vector entry at a time (quadratic on 20 000 custom properties; 3 s of the suite). Batch the erase. |
| [#1142](https://github.com/thnak/Tessera/issues/1142) | V1-M3 | The CPU half is fixed here (see 3.1); the pacer refresh-source question (hello p50 17.4 ms on a 180 Hz display) is separate and still open. |

Not measured in this pass, with the reason: the live-resize storm end to end (needs a real window and
GPU timestamps; the per-step layout cost is the `container_resize` stage above, 8.7 to 3.2 ms on L, and
swapchain recreation is covered functionally by `app_window_resize`), typing in the notes search and
theme toggle (the notes app has no scripted-input or bench flag; its `--seed` is a boolean that loads
three notes, not a count), and a larger TSX project for the compiler (the only large input is staged by
the gallery's CMake).

## 5. Reproducing

```bash
# L: profile the steady text-change frame
cc -O1 -g -shared -fPIC -o libsampler.so tools/bench/linux_sampler/sampler.c -ldl
cd build/ci/tests/benchmarks/cpu
LD_PRELOAD=$OLDPWD/libsampler.so TESSERA_SAMPLE_OUT=run.samples ./tessera_benchmark --profile 800
python3 tools/bench/linux_sampler/report.py run.samples --top 25
python3 tools/bench/linux_sampler/report.py run.samples --under layout   # only stacks through layout
python3 tools/bench/linux_sampler/report.py run.samples --callers compare # who calls string compare

# L: where the heap goes (live and peak bytes by call stack)
cc -O1 -g -fno-omit-frame-pointer -shared -fPIC -o libheap.so tools/bench/linux_heap/heap.c -ldl -lpthread
HEAP_OUT=run.heap LD_PRELOAD=$PWD/libheap.so ./tessera_benchmark --profile 3
python3 tools/bench/linux_heap/report.py run.heap 30
```

```powershell
# W: the budget run, the stage profile and the scroll twin
build\vs2026\tests\benchmarks\cpu\Release\tessera_benchmark.exe tests\golden\perf\cpu_benchmark.txt
build\vs2026\tests\benchmarks\cpu\Release\tessera_benchmark.exe --stage-profile --runs 9
build\vs2026\tools\bench\tessera\Release\tessera_bench_list1000.exe --frames 300 --vsync 0 --font <ttf>
```
