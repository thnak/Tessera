# Baseline for ADR-085 to ADR-089 (Linux, GCC, perf)

Measured 2026-12-04 on `main` at `cd484562`, to decide whether
[ADR-085](../../decisions/ADR-085-typed-style-values.md),
[ADR-086](../../decisions/ADR-086-symbols-not-strings.md),
[ADR-087](../../decisions/ADR-087-dormant-subtrees-and-windowing.md),
[ADR-088](../../decisions/ADR-088-build-time-style-resolution.md) and
[ADR-089](../../decisions/ADR-089-structure-journal.md) can start, and to give their measurement
gates a Linux baseline (the numbers in the ADRs are MSVC on Windows). This is the slice 0 baseline;
repeat it after each slice with the same commands.

## Setup

- Box: thnak-remote, 28 cores, 61 GB, Ubuntu, GCC 15.2, Mesa lavapipe (llvmpipe, LLVM 21.1.8).
- Build: `cmake --preset release` (warnings as errors) in `~/Tessera-adr`, then in
  `samples/guibench`: `cmake --preset release -DTESSERA_SOURCE_DIR=$HOME/Tessera-adr` and
  `cmake --build --preset release --target guibench`.
- `guibench --bench` needs a window. Run it on a headless Weston:

  ```bash
  export VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json XDG_RUNTIME_DIR=/tmp/xdg-adr
  mkdir -p $XDG_RUNTIME_DIR && chmod 700 $XDG_RUNTIME_DIR
  weston --backend=headless --socket=wl-adr --idle-time=0 &
  export WAYLAND_DISPLAY=wl-adr
  ./build/release/guibench --rows 3000 --bench 7 --bench-only filter
  ```

- The ICD file is `lvp_icd.json`; the `.x86_64` name in CLAUDE.md does not exist on this box.
  Without `WAYLAND_DISPLAY` the bench prints `skipped (no window backend ...)` and exits 0, so check
  that a `bench <name> rows=...` line appears.
- `sudo -n perf` works but drops the environment, so a profile run as `sudo perf record -- guibench`
  is a profile of a skipped run. Attach instead, after the bench starts, so start-up (building 3,000
  rows) is excluded:

  ```bash
  ./build/release/guibench --rows 3000 --bench 50 --bench-only filter > /tmp/gb.log 2>&1 & PID=$!
  until grep -q bench-begin /tmp/gb.log; do sleep 0.2; done
  sudo -n perf record -q -F 1999 -p $PID -o /tmp/adr-filter.data
  sudo -n perf report -i /tmp/adr-filter.data --comm guibench --percentage relative \
      --no-children --sort symbol --stdio
  ```

  `--comm guibench` keeps the UI thread and drops the lavapipe rasterizer threads (about 2m20s of
  CPU per 25 s of wall). The release build has no frame pointers, so this is a flat profile like the
  WPR one in ADR-089: it says where time sits, not which caller owns it.

## Probe table (3,000 rows, median of 7)

| Probe | wall ms | UI-thread CPU ms | Whole-tree path taken |
|---|---|---|---|
| menu | 38.5 | 20.6 | no (scoped sync, 11 layout nodes) |
| compare | 37.5 | 19.8 | no (110 layout nodes) |
| segment | 46.6 | 24.3 | no |
| filter | 258 | 247 | yes, `layout_input_force_all=1`, 42,919 nodes restyled |
| sort | 207 | 194 | yes, 48,002 nodes |
| search | 343 | 331 | yes, mostly (rebuild 0.57 per iteration) |
| page-messages | 389 | 356 | yes, 39,226 nodes |
| live-tick, hover, scroll, idle | 25.5 | 4.6 to 5.2 | no (wall is the 25 ms frame pacing floor under lavapipe) |

A 300-iteration menu run gives median 30.0 ms wall and 21.1 ms CPU, so the 7-iteration figure is
slightly pessimistic for the cheap probes.

## What differs from the ADRs

- ADR-089 says menu and compare cost 83 to 88 ms because one structure epoch forces whole walks.
  Here they cost about 38 ms and take no whole walk: `whole_walk_sync=0`, `style_tree_rebuild=0`,
  `layout_input_force_all=0`. The sample toggles always-present nodes, so these two probes do not
  exercise the journal. The probes that do are filter, sort, search and the page switches, and
  those replace tens of thousands of nodes, which is the case ADR-089 says stays high and
  ADR-087 targets.
- The gate numbers (at most 8 ms) were set against the Windows figures. The owner has to say which
  platform is the reference (open question at the end of ADR-089).
- `scripts/check_hot_path_strings.py` (ADR-086 slice 0) does not exist yet.

## UI-thread profile, share of the `guibench` thread

### menu (21 ms of UI CPU): not string-bound

| Self | Symbol |
|---|---|
| 14.59% | `std::__introsort_loop` |
| 8.35% | `paint::` |
| 8.26% | `a11y::` |
| 5.14% | `layout::LayoutReadModel::publish` |
| 4.70% | `__memmove_avx_unaligned_erms_rtm` |
| 2.71% | `style::parse_background_layers` |
| 2.16% | `a11y::` |
| 1.91% | `style::SceneStyleTree::find_slot` |
| 1.27% | `_int_malloc` |
| 1.08% | `style::` |
| 1.03% | `style::StyleDefaults::id` |
| 1.03% | `entry_SYSRETQ_unsafe_stack` |

The first four rows are 36% of the thread and none is a string cost. `LayoutReadModel` sorts and
publishes boxes (ADR-089 slice 6, "layout read model in tree order"), `last_modal` is an a11y
walk (48,377 modal visits per rebuild, see `a11y_modal_visits`), `paint_node_body` is paint. The
string entries of ADR-085 sum to about 5% here.

### filter (213 ms)

| Self | Symbol |
|---|---|
| 5.07% | `Node::remove_child` |
| 4.23% | `frame::DiffingStyleProvider::resolve` |
| 4.08% | `animation::StyleBridge::sync_node` |
| 3.32% | `__memcmp_avx2_movbe_rtm` |
| 3.25% | `style::` |
| 3.18% | `style::` |
| 3.13% | `paint::` |
| 2.46% | `tessera::app::` |
| 2.39% | `_int_malloc` |
| 2.27% | `style::SceneStyleTree::find_slot` |
| 2.03% | `style::StyleDefaults::id` |
| 1.90% | `cfree@GLIBC_2.2.5` |
| 1.89% | `layout::detail::` |
| 1.84% | `style::SelectorIndex::match` |
| 1.77% | `_int_free_merge_chunk` |

### sort (203 ms)

| Self | Symbol |
|---|---|
| 8.96% | `Node::remove_child` |
| 3.89% | `frame::DiffingStyleProvider::resolve` |
| 3.80% | `__memcmp_avx2_movbe_rtm` |
| 3.59% | `animation::StyleBridge::sync_node` |
| 3.35% | `tessera::app::` |
| 3.14% | `style::` |
| 2.89% | `style::` |
| 2.44% | `style::MatchedStyleMemo::find` |
| 2.40% | `style::SelectorIndex::match` |
| 2.34% | `paint::` |
| 2.18% | `__memmove_avx_unaligned_erms_rtm` |
| 2.06% | `style::SceneStyleTree::find_slot` |
| 2.05% | `style::SceneStyleTree::fill_view` |
| 1.97% | `style::` |
| 1.84% | `layout::detail::` |

### String-shaped entries, summed

Same entries as the ADR-085 table, matched by name in the flat profile (percent of the UI thread).
`memcmp` is only partly a style cost, so the sums are upper bounds.

| Entry | menu | filter | sort |
|---|---|---|---|
| `StyleDefaults::id` and `find` | 1.3 | 2.7 | 2.4 |
| `ComputedStyle::find` and `find_normalized` | 1.5 | 2.6 | 2.2 |
| `lower_bound_in` | 1.1 | 3.2 | 2.9 |
| `memcmp` | 1.0 | 3.8 | 4.5 |
| `MatchedStyleMemo::find` | 0 | 1.6 | 2.4 |
| trim, isspace, lower | 0.2 | 1.0 | 1.2 |
| string-keyed `_Hash_bytes` | 0.0 | 0.9 | 1.0 |
| **Sum** | **5.1** | **15.8** | **16.6** |
| `SelectorIndex::match`, `matches_compound`, `matched_rules` | 0 | 4.0 | 5.5 |
| `aria_value` and friends | 2.6 | 0.5 | 0.6 |
| `Node::remove_child` | 0 | 5.1 | 9.0 |
| `parse_*` (style) | 3.0 | 0.7 | 0.6 |

## Reading for the ADRs

- ADR-085 and ADR-086: the string-shaped share is about 16% on filter and sort (ADR-085 estimated
  about 20% on Windows) and about 5% on menu. The gate "under 5%" is reachable only where the
  scene is restyled wholesale.
- ADR-089: `Node::remove_child` (5 to 9%) is a linear removal from a child vector and shows only in
  the replace-thousands cases. The `LayoutReadModel` sort (14.6% of menu) is independent of the
  journal and is the largest single cost of the cheap probes. Both are cheap to land on their own
  (ADR-089 slices 5 and 6).
- ADR-087: sort, filter, search and page switches are the probes it targets; the profile is flat
  across the style, layout and animation syncs, so only a smaller realized node count helps.
- ADR-088: `SelectorIndex::match` and `MatchedStyleMemo::find` are 5.6 to 7.9% on filter and sort and
  about 0 on menu.

Raw data: `/tmp/adr-{menu,filter,sort}.data` on thnak-remote (not kept in the repository).

## Slice 0 instrumentation (landed with this note)

Two measurements the ADR gates need, added to the existing probe rather than a new tool.

- **Parse counters** (ADR-085 gate 1, ADR-086 gate 1).
  [`parse_counters.hpp`](../../include/tessera/foundation/value/parse_counters.hpp) counts calls of the
  `parse_color`, `parse_length`, `parse_number` and `parse_time` definitions (18 sites in style,
  layout, paint, text, animation and frame; a top-level `parse_color` counts once, nested colours do
  not). Compiled in with `-DTESSERA_PARSE_COUNTERS=ON` (on in the `dev` and `ci` presets, off by
  default so a release build pays nothing). `frame_alloc_probe` prints `parses/frame` per row.
  Compiler-side parsers (`src/compiler`) are not counted: they run at build time.
- **Structural-toggle row** (ADR-089 gate 4). `frame_alloc_probe --only structural-toggle --cards 2000`
  inserts three nodes under one card on one frame and removes them on the next, in a 6,001-node scene.
  It also runs by default, at 2,000 cards only.

Measured on the same box with `-DTESSERA_PARSE_COUNTERS=ON` (`--frames 60 --warmup 20`):

| Row | nodes | allocs/frame min / mean / max | style rebuilt | parses/frame (color, length, number) |
|---|---|---|---|---|
| idle | 601 | 0 / 0.0 / 0 | 0 of 60 | 0, 0, 0 |
| size-change | 601 | 49 / 91.0 / 115 | 60 of 60 | 2.0, 26.0, 39.0 |
| structural-toggle | 6,001 | 14 / 86.3 / 188 | 60 of 60 | 0.0, 11.0, 10.5 |

`alloc_per_frame_tests` still passes (7 rows within budget). The probe's host is light (about 1.9 ms per
structural-toggle frame), so it counts allocations and whole-tree rebuilds, not the guibench cost.
The steady idle frame parses nothing and allocates nothing, so gate 1 holds for idle today; the
rows with a change are the ones the ADR-085 slices have to bring to zero.

## A real three-node change in guibench (`struct3`)

`guibench --bench N --bench-only struct3` inserts three nodes under the first child of the root on one
iteration and removes them on the next, with no class-toggle workaround (the `menu` and `compare`
probes never change the tree, see above). 3,000 rows, median of 15, Linux GCC, lavapipe:

| Probe | wall ms | UI-thread CPU ms |
|---|---|---|
| struct3 | 44.6 | 31.7 |
| menu (class toggle, for comparison) | 38.5 | 20.6 |
| idle | 25.5 | 4.6 |

Counters per iteration: `style_tree_rebuild=0`, `style_nodes_resolved=1.4`, `whole_walk_sync=0`,
`scoped_sync=1`, `layout_input_force_all=0`, `layout_input_nodes=3.4`, `a11y_build=1` with
`a11y_modal_visits=48,378`. So today a small structural change already takes the incremental
style and layout-input paths (`SceneStyleTree::reconcile`, scoped syncs), and the 220 ms recorded in
`samples/guibench/IDIOMS.md` is out of date. The 220 ms was before those paths landed.

UI-thread profile of the same run (`perf record -g --call-graph fp -p`, 200 iterations after
`bench-begin`, share of the `guibench` thread):

| Group | Share | Symbols |
|---|---|---|
| Layout result apply and publish | about 39% | `LayoutReadModel` sort 10.7, `collect_retained_boxes` 6.1, `boxes_follow_tree` 5.7, `publish` 3.6, `apply_node` 3.5, `refresh_box` 3.4, `make_box` 2.8, `YGNodeGetHasNewLayout` 2.4 |
| Paint | about 10% | `paint_node_body` 6.7, `parse_background_layers` 2.1, `paint_gradient` 0.8 |
| Accessibility rebuild | about 5% (more below the top rows) | `aria_value` 2.6, `last_modal` 2.4 |
| Style engine | about 5% | `find_slot` 2.1, `compute` 1.0, `lower_bound_in` 0.9, `StyleDefaults::id` 0.7 |

Reading: the cost left in a small structural change is proportional to the scene (about 48,000 nodes),
and it sits in applying and publishing layout boxes and in the accessibility and paint walks, not in
the style tree or the structure epoch. A journal-driven style patch (ADR-089 slice 2) would act on
about 5%. The work that moves this probe is ADR-089 slices 3 and 6 (layout input roots from the
journal, the layout read model in tree order) and an incremental accessibility build.

## After ADR-089 slice 6 (layout read model index)

`LayoutReadModel` used to sort its id table on every publish unless the ids happened to be in tree
order; guibench's are not (the list items take ids from the generated code), so the sort ran on each
layout pass. It now keeps the boxes in tree order and an id index that a publish patches when the tree
changed by one contiguous run (up to 256 ids), and rebuilds only past that. Same box, same commands,
UI-thread CPU median (3 runs for struct3):

| Probe | Before (ms) | After (ms) |
|---|---|---|
| struct3 | 31.7 | 24.4 to 24.9 |
| menu | 20.6 | 13.4 |
| filter | 246.8 | 213.3 (within the run to run noise of a probe that replaces 40,000 nodes; it takes the rebuild path) |

`ctest`: 1,020 of 1,020 pass. `layout_read_model_index_tests` replays random insert, remove, move and
shuffle edits against a reference; a one-line mutation of the shift made it fail.

### struct3 profile after slice 6 (UI-thread share, same method)

`main_cpu_median_ms=27.2` under the profiler (24.4 to 24.9 without it). The read-model sort is gone from
the list. What is left, all proportional to the 48,000-node scene:

| Group | Share | Symbols |
|---|---|---|
| Layout result rebuilt and applied | about 28% | `collect_retained_boxes` 7.3, `boxes_follow_tree` 6.5, `apply_node` 4.3, `refresh_box` 3.9, `make_box` 3.5, `YGNodeGetHasNewLayout` 2.5, `publish` 1.8, `patch_index` 0.8 |
| Paint walk | about 12% | `paint_scene` 11.6 (`paint_node_body` 7.7 self), `parse_background_layers` 2.4 |
| Accessibility | about 5.4% (top rows only) | `last_modal` 2.8, `aria_value` 2.6 |
| Style engine | about 6% | `find_slot` 1.6, `lower_bound_in` 1.1, `compute` 0.9, `find` 0.8, `StyleDefaults::id` 0.7 |

Why the layout group is whole-tree: `RetainedTree` only patches the previous box list when the tree shape
is unchanged (`state.collected_epoch == state.structure_epoch`, `layout_retained.cpp`). A child-list change
bumps `structure_epoch`, so the pass runs `collect_retained_boxes` over every node and returns
`changed_all`, and `apply_layout` then takes the full path (`boxes_follow_tree` plus `apply_node` over
every node). The layout *input* side is already incremental (`layout_input_nodes=3.4`); the result side is not.

## After the layout result splice (ADR-089, result side of slice 3)

`RetainedTree` no longer rebuilds the whole box list when children are inserted or removed. Each node
keeps its box as an offset from its parent's box, `reconcile_children` flags the parents whose child
list changed (`shape_changed`, and `shape_below` up the chain), and `update_retained_boxes` splices the
list: boxes of a new subtree are collected on the side and inserted at the cursor (and listed in
`result.changed`), boxes of removed children are erased, and `subtree_boxes` is kept consistent. A
reorder of the surviving children, a moved node and a grid container that changed still take the full
walk. The apply side stays incremental after a structural change when
`structure_changes_covered` proves every node inserted since the last apply is in `result.changed`
(it reads the structure journal); an insert it cannot find in the list, a replaced twin with the same id,
or an unreadable cursor applies in full.

Same box, same commands, UI-thread CPU median:

| Probe | Before (ms) | After (ms) |
|---|---|---|
| struct3 | 24.4 to 24.9 (after slice 6), 31.7 (baseline) | 13.5 to 14.0 |
| menu | 13.4 | 13.6 |
| filter | about 247 | 247 to 250 |
| sort | about 194 | 155 to 197 |
| search | about 331 | 332 to 344 |
| page-messages | about 356 | 355 |

The probes that replace thousands of nodes did not move: they take the same work as before (a splice of
that size costs about what the full walk did). `struct3` is now under one 60 Hz frame.

`layout_splice_tests` replays 600 random edits (insert at a position, remove any child, add a
container, replace a node by a twin with the same id, reorder, resize) against a from-scratch layout and
compares scene bounds, box order and box values after every edit; 44 steps stayed incremental across a
structural change and 21 took the full apply, as designed. It also found a bug that exists on
`cd484562` (a node created under a `display: none` ancestor read NaN from the old engine where a cold layout gives
zero; `refresh_box` now reads it as zero). `ctest`: 1,021 of 1,021 pass.

## After skipping the modal search (accessibility)

The accessibility build looked for the modal dialog with `last_modal`, a walk of every node (it called
`aria_hidden` and `aria_modal` on each, so two aria-table scans per node) on every build:
`a11y_modal_visits=48,378` per `struct3` iteration, 10.2% of the UI thread self plus most of
`aria_value`'s 3.3%. A dialog is rare, so `NodeMetadata` now keeps a process-wide count of nodes that
carry an `aria-modal` attribute (set, clear and destructor maintain it, the same pattern as
`scene_focus_trap_count`) and the build skips the walk while it is zero. The rest of the build,
`Builder::visit`, was 0.6% and already prunes, so it is left alone.

UI-thread CPU median, same box and commands:

| Probe | Before (ms) | After (ms) |
|---|---|---|
| struct3 | 13.5 to 14.0 | 8.7 to 8.9 |
| menu | 13.6 | 8.7 |
| compare | not measured | 11.4 |

`a11y_modal_visits` is 0 per iteration. The idle floor under the profiler is 4.6 ms, so a three-node
structural change now costs about 4 ms above it. `aria_modal_tests` checks the count through set,
replace, clear and destruction, and that the build still marks the nodes before a modal dialog inert.
`ctest`: 1,022 of 1,022 pass.

## After the paint investigation, the read model, the slot index and the accessibility order

A profile of `struct3` against `idle` (same iterations, symbol by symbol, subtracting idle's samples)
isolates what a three-node change costs above the idle floor (about 4 ms). Share of that excess:
paint about 38%, `LayoutReadModel::publish` and `patch_index` about 30%, string-keyed style lookups about
16%, accessibility about 8%, the old engine `layoutAbsoluteDescendants` about 8%.

Findings and changes, each measured A/B on the same box (binaries built from the same tree, alternating
runs, UI-thread CPU median, 3,000 rows):

| Step | struct3 before (ms) | after (ms) |
|---|---|---|
| `LayoutReadModel`: one pass per publish into a spare buffer, the content box derived on read instead of stored, index patched in place with selects instead of branches (`publish` 0.85 ms to 0.37 ms for 48,000 boxes in isolation) | 9.0 | 8.7 |
| `SceneStyleTree` node-to-slot table: open addressing (`SlotIndex`) instead of `std::unordered_map` | 8.7 | 8.2 |
| Accessibility build tests the clip before it resolves the style of a node (a scrolled-out row never needs its style) | 8.2 | 7.2 |

`struct3` is **7.1 to 7.3 ms**, under the 8 ms gate. Other probes on the same build: menu 7.1, compare 9.9,
segment 9.8, idle 4.8; filter 240, sort 169, search 335, page-messages 353 (the probes that replace tens
of thousands of nodes, which need ADR-087). The new column `settled_cpu_median_ms` in the bench line is
the same iteration including its two settle frames (struct3 17.0, idle 14.2), so a change that only
moves work into the settle frames cannot hide.

Paint: the window driver's `AppHost::paint_scene` never passed the per-node paint cache, the draw-list
cache or the `background-image` parse memo, so it re-emits every visible node (about 570 of 3,900 visited
per pass, `paint_nodes` and `paint_culled_nodes` in the counters) on every presented frame; the damage
region after a three-node insert covers everything below it. Two changes landed anyway:
`FramePipeline::invalidate_paint_cache_under` drops only the records of the restyled subtrees (and the
retained lists of their ancestors) after a restyle that patched the style tree, where the whole cache went
before (`frame_paint_cache_tests` now asserts the root and an unrelated sibling keep their records and the
inherited colour is still repainted), and `paint_scene` borrows the pipeline's `background-image` memo
(`parse_background_layers` 3.7% to 2.5% of the profile). Neither moves guibench, because the window
path does not read the paint cache; wiring that path to it is the larger paint item.

`ctest`: 1,120 tests, none failing (window tests skipped). New: `slot_index_tests` (40,000 random
operations against a reference map, backward-shift deletion, a stale slot not erasing a reused address).


## ADR-087 slice 0: memory slope and probes by size

`guibench --bench` now prints `bench-memory rows= nodes= resident_mib= bytes_per_node=` once, at rest,
before the scenarios (node count by walking the scene, resident set from `/proc/self/statm`). Linux GCC
release build, headless Weston, one run each, idle scenario:

| rows | nodes | resident MiB | idle UI-thread CPU (ms) | idle incl. settle (ms) |
|---|---|---|---|---|
| 30 | 869 | 148 | 2.8 | 8.4 |
| 300 | 5,189 | 160 | 2.9 | 8.8 |
| 3,000 | 48,389 | 281 | 4.8 | 14.0 |
| 30,000 | 480,389 | 1,464 | 12.5 | 41.1 |

- **Marginal memory is about 2.9 KB per node**: (281 − 160) MiB / 43,200 nodes between 300 and 3,000
  rows, and (1,464 − 281) MiB / 432,000 nodes between 3,000 and 30,000. The 5.7 KB per element of the
  ADR is the whole-process figure (a 148 MiB floor at 30 rows) divided by elements, not the slope.
- **An idle frame is not free**: 2.8 ms at 869 nodes, 12.5 ms at 480,389 nodes (about 26 ns per node
  per frame), so a static 30,000-row page spends a frame budget on nothing. That is the per-frame walk
  that dormant subtrees remove.
- Heavy probes at 3,000 rows (5 iterations, counters per iteration): **filter** 256 ms (`style_nodes_resolved`
  43,208, `layout_input_nodes` 43,586, `layout_input_force_all` 1), **page-messages** 358 ms
  (`style_nodes_resolved` 39,837, `style_tree_rebuild` 0.6). Both visit about every node: the generated
  list diff detaches every item (`Node::remove_child`, one at a time) and reinserts the survivors, so
  every cache sees them as new. In the filter profile `memmove` is 17% of the thread (vector erase and
  insert in `children_`), then `remove_child` 4%, and the rest is the flat per-node style, layout-input,
  animation-bridge and layout sync (no function above 4%). The call graph is not usable on this build
  (no frame pointers in libc), so the attribution is by self time.

What this says for the order of ADR-087: dormancy (slice 1) removes the per-frame walk, but the
filter, search and page-switch probes also pay the detach and reinsert of every surviving item, and for
search the rebuild of 3,000 rows. Those need the keep-caches-on-reattach slice (3) and windowing (4).

## ADR-087 slice 1: parked subtrees (`content-visibility`)

A node can park its children (`Node::park`, `live_children()`): the style, layout, paint, hit-test,
accessibility, focus and animation walks iterate `live_children()` and so visit the node and nothing
below it. `content-visibility: hidden` parks always; `auto` parks while the node's last layout box is
outside its scrollport plus one scrollport each side (`Dormancy::update`, run in the frame's window loop
next to the virtual-list sync, only on frames with style, layout, paint or children dirt). A parked node
lays out as an empty border-box of the height it was measured at (else `contain-intrinsic-size`). Nodes
a list has just built park before they are styled (`Dormancy::park_unplaced`, between the style tree's
reconcile and its restyle), so the first materialization does not style and lay out their children.
guibench opts in with `content-visibility: auto` on `.orow` and `.message`.

3,000 rows, UI-thread CPU median ms (Linux GCC release, headless Weston, 11 iterations), before and after:

| probe | before | after | nodes resolved (before, after) |
|---|---|---|---|
| filter | 239 | 99 | 43,208, 12,176 |
| sort | 203 | 88 | 48,002, 12,536 |
| search | 309 | 126 | 27,651, 20,065 |
| page-messages | 342 | 60 | 39,226, 6,412 |
| idle | 4.8 | 4.3 | 0, 0 |
| struct3 | 7.2 | 7.6 | 1, 1 |

None of the heavy probes reaches the 8 ms gate. What remains is per-row work that parking cannot remove:
the 3,000 row hosts and row boxes (about 4 nodes per row are still styled, laid out and journalled on a
reorder or a filter), the list diff's detach and reinsert, and the allocation of the rows a filter or
a search brings back (`search` and `filter` rebuild items that were torn down). Those are the
windowing slice (4): rows that are not near the viewport should not exist. `struct3` is 0.4 ms slower
because a structure change now also runs the window pass.

Two things were found on the way. `update_children` in the retained box walk moved the tail of the box
list once per removed or added child (17% of the thread in the filter profile, a `memmove` of the
whole result per gap); it now rebuilds one parent's range in a scratch buffer and splices it once
(`layout_splice_tests` gained an op that removes and inserts several children in one step), which took
about 10% off filter by itself. And the guibench memory slope is 2.9 KB per node (slice 0 above).

## Where the memory is (3,000 rows, parked rows, idle, 2026-12-04)

Resident 282 MiB from `/proc/PID/smaps`: [heap] 159 MiB, anonymous maps 39 MiB, libLLVM (the lavapipe
rasterizer) 55 MiB, other libraries and the binary about 25 MiB. The 148 MiB floor of the 30-row run is the
same libraries plus GPU-side buffers; it is not scene memory.

`mallinfo2` on the same run: main arena 204 MB, **in use 166 MB**, free 38 MB (19% of the arena), mmapped
52 MB. So most of the heap is live data, not a freed high-water mark: a first reading of this section, from
an `LD_PRELOAD` malloc counter, said the opposite and is withdrawn. That counter did not hook the aligned
allocations (`Node` is allocated aligned) and counted only size classes with more than 2,000 live blocks, so
its 41 MiB total was a floor, not the heap. It does show that `RetainedNode` (336 bytes) has only 6,660 live
instances because parked rows free theirs, which is why shrinking it, or `StyleNode`, would save little.

**Attribution (heaptrack, same scene, installed on the box).** Peak heap 203 MB (the peak is the first
materialization, before rows park), by allocation site:

| site | peak | note |
|---|---|---|
| `libvulkan_lvp` (the software GPU) | 66 MB | a test-box artifact: a real GPU driver keeps this on the device |
| `Node` and other aligned `operator new` (80,000 calls) | 46 MB | both pages are built (keep-alive branches), so about 80,000 nodes exist, not 48,000 |
| retained layout tree (`layout_retained.cpp sync_node`) | 18.8 MB | 224,000 allocations: old engine nodes, `RetainedNode`, its vectors |
| style tree slots (`SceneStyleTree::add_slot`) | 16.5 MB | 2,117 calls: the slot vectors |
| paint data (`NodeMetadata::set_paint_data`) | 6.9 MB | 30,000 calls, about 230 bytes each |
| layout input (`fill_layout_input`) | 5.0 MB | |
| layout read model | 3.9 MB + 0.8 MB | |
| style resolve, style clones, animation bridge, paint sync | 3.1 + 3.0 + 2.3 + 2.3 MB | one allocation per node each |
| text measure cache | 2.6 MB | |

So of the 203 MB, about a third is the rasterizer, another third is `Node` (aligned allocation, 320 bytes
each, 80,000 of them because the keep-alive pages are built up front), and the retained layout and style
tree are the next two. Shrinking `RetainedNode` or `StyleNode` would touch only the 18.8 and part of the
16.5 MB, and parked rows already free most of that in steady state. The levers with evidence behind them are
the number of nodes that exist (ADR-087's lazy build of a keep-alive branch, slice 6, and windowing) and
`Node`'s own 320 bytes, not the two records this note started from.

Giving freed pages back is a separate, smaller question. `runtime::HeapTrimPolicy` (idle only, cached share
at least 25% and 32 MiB, quiet for 2 s, no growth between samples, a 30 s interval that doubles while trims
reclaim under 16 MiB) is in place and, on this scene, correctly does nothing: 19% cached is under the
threshold, so there is no trim and no page-fault storm to follow it.

## Isolating the UI thread (2026-12-04)

Every UI-thread CPU figure above was taken with the process free to run anywhere, on a 28-thread Xeon
(14 cores, 2 threads each) where Mesa's llvmpipe starts one rasterizer thread per hardware thread. Two
findings changed how those numbers are read.

- **The same build, pinned to one core, costs 2.6 to 2.7 times less UI-thread CPU** (`taskset -c 2`,
  3,000 rows, median ms per iteration): idle 2.38 to 0.90, filter 9.4 to 3.6, sort 9.4 to 3.7, search 6 to 8
  to 3.7. The code did not change. The likely cause is core migration and sharing a physical core and the
  last-level cache with rasterizer threads; this was not separated further (no per-cause counters were taken).
- **The bimodal `page-messages` (about 8 or 12 to 13 ms from run to run) is this effect**: pinned, six runs
  in a row gave 4.96 to 5.14 ms. It was never two code paths; which core the scheduler gave the process decided it.

Pinned, with the benchmark's own action (`act`) timed apart from the engine (update, style, layout, paint):

| rows | scenario | main CPU | act (app) | engine |
|---|---|---|---|---|
| 3,000 | filter | 3.6 | 0.9 | 2.7 |
| 3,000 | sort | 3.7 | 1.0 | 2.6 |
| 3,000 | search | 3.7 | 0.9 | 2.8 |
| 3,000 | page-messages | 5.1 | 0.0 | 5.1 |
| 3,000 | idle | 0.9 | 0.0 | 0.9 |
| 30,000 | filter | 12.2 | 8.9 | 3.3 |
| 30,000 | sort | 14.2 | 11.0 | 3.1 |
| 30,000 | search | 11.9 | 8.5 | 3.3 |
| 30,000 | page-messages | 5.1 | 0.0 | 5.1 |
| 30,000 | idle | 0.9 | 0.0 | 0.9 |

**What it means for the gates.** The 8 ms bar holds at 3,000 rows in every scenario (the worst is the page
switch, 5.1 ms), and the engine part of filter, sort and search grows 1.2 times from 3,000 to 30,000 rows
(the 1.5 times gate holds); the growth of the total is the benchmark's `publish_orders`, which is O(N) by
construction. The page switch does not grow with N at all.

**Limits.** One Xeon, Linux GCC, lavapipe, 40 iterations, two runs per row (they agree within 2%). Pinning
the whole process also pins the rasterizer threads onto the same core, so wall-clock columns are meaningless
in this mode, and a real GPU build would not have those threads at all, which is the case this mode stands in
for. It does not say what a 4-core laptop with the rasterizer on the CPU would measure. The unpinned runs
remain the right way to compare two builds on the same box (the ratio held), but not to quote an absolute
against the 8 ms bar. `samples/guibench/bench-isolated.sh` is the recipe.

## ADR-085 follow-up: what the isolated profile pointed at (2026-12-04)

A `perf record` of the UI thread alone (pinned, filter scenario, 3,000 rows) put string-keyed style reads at
about 10% of the thread and selector matching under 1% (ADR-088, "Slice 0 measurement"). Callers, found with
`--call-graph dwarf` on the paint and layout side, each a lookup of a property most nodes do not set:

- `has_mask_image` parsed `mask-image` with `parse_background_layers` on every paint of every node (3.5%);
- `paint_box_shadows` parsed `box-shadow` twice per node per frame, outer and inset (1.2%, plus `parse_color`);
- the flags `has_filter`, `has_transform`, `has_z_index` and `has_backdrop_filter` of the derived paint style
  were computed from `raw(...) != nullptr`, and `raw` falls back to the registry default (`none`, `auto`), so
  every flag was true for every node and none of them skipped a parse or a lookup. They now test the style's own
  entries (the delta never stores a value equal to its default).

Fixes: `has_mask_image` and `has_background_image` are derived once per shared style, box shadows are parsed
once per shared style (`DerivedSlot::BoxShadows`; a different current colour is parsed fresh, not cached), and
the four flags are real. Pinned, 3,000 rows, median UI-thread ms before then after: filter 3.50 to 3.19, sort
3.55 to 3.31, idle 0.89 to 0.68, page-messages 5.15 to 4.76 (idle -23%, the others -7 to -9%). Two runs per row,
within 3% of each other. What is left is spread thin: `lower_bound_in` 2.8% on idle, the content-visibility read
of every node in the dormancy walk, `layout::computed_property` on a layout pass, `filter_value` and
`backdrop_filter_value` for nodes that do set one. The typed value table of ADR-085 is the structural fix for
those; no further point fix was made because none is above 1% on its own.

## Retained layout: child lists rebuilt in one step (2026-12-04)

Measured on a list that is not windowed (`windowing="off"`, `samples/guibench --rows 30000`, 480,391 nodes,
process pinned to one core). A `perf record --call-graph dwarf` of the filter scenario put 23% of the UI thread
in the retained layout's `sync_node`: 14% was its own time, and the hot instructions were an unrolled
`std::find` over `vector<RetainedNode*>` (`reconcile_children` searching `desired` for every existing
child), and 5.7% was `memmove` from `children.erase/insert` and the old engine's `removeChild/insertChild`, one
O(children) edit per changed child. A pass that hides or shows thousands of rows is therefore quadratic.

`reconcile_children` (now `layout_retained_reconcile.cpp`) tests membership through a per-node
`desired_slot` and, when eight or more children leave, join or move, replaces the whole list with the new
the old engine's patch `YGNodeSpliceChildren` (layout and cache of the children that stay are kept). Below eight changes
the per-child edits stay. `UI-thread engine_cpu_median_ms`, same binary otherwise: **filter 1089 to 925 ms
(-15%), sort 1469 to 646 ms (-56%)**. `layout_retained_bulk_tests` checks every shape of change against the
from-scratch layout and counts the bulk path. Windowed lists (the default for eligible `.map`) never had
this many children, so their numbers do not move.

## guibench as the spec asks: rows are not virtualized (2026-12-04)

gui-bench's `app` scenario requires real, non-virtualized rows, so the orders table and the Messages feed are
`windowing="off"` in `samples/guibench` (they were windowed by default, 520 nodes whatever `--rows`).
`--rows 3000` (48,391 nodes), pinned to one core, Linux GCC, UI-thread CPU median of 15, ms:
idle 1.2, menu 2.5, compare 3.6, segment 3.8, live tick 2.2, hover 2.1, struct3 6.5, scroll 16.9,
**filter 61, sort 45, search 99, page-messages 37**. At 144 Hz a frame is 6.9 ms, so the last four and the
scroll are over it; the windowed figures quoted before (filter 3 ms) belong to the spec's `list` scenario, not
to this one. Node count against the spec: IDIOMS.md.

## The gate re-measured, and two engine costs (2026-12-23)

`samples/guibench --rows 3000 --bench 15`, Linux GCC 15.2, lavapipe, pinned to one core
(`bench-isolated.sh`, `CPU=4`), median of three runs of the median `main_cpu_median_ms`. The box load
average was 1 to 3 when the runs started and 8 when they ended (other builds). "Before" is main at
`b862cc4b4`; the gate is 8 ms (ADR-087 and ADR-089).

| probe | before | after | after, windowing on |
|---|---|---|---|
| idle | 3.9 | 1.8 | 1.6 |
| menu (export) | 5.4 | 2.7 | 2.1 |
| compare | 7.4 | 4.9 | 4.6 |
| filter | 59 | **41** | 6.1 |
| sort | 58 | **27** | 6.0 |
| search (key-search) | 50 | **45** | 6.5 |
| segment | 4.9 | 4.9 | 4.2 |
| page-messages (both switches) | 78 | **59** | 7.7 |
| live-tick | 3.4 | 3.1 | 1.5 |
| hover | 1.6 | 1.4 | 1.0 |
| scroll | 8.4 | 2.9 | 2.0 |
| struct3 | 21 | **9.6** | 2.8 |

"Windowing on" is the same sample with `windowing="off"` removed from the orders table and the Messages
feed; the sample as authored keeps real rows, as gui-bench asks.

The two costs, found with `perf` on the UI thread:

- **One view timeline per rendered node.** A sheet with any `@keyframes` (the spinner) made the style
  bridge ask for a `view()` pair on every node it visited, and every frame then resolved and synced all of
  them. The bridge now asks only for a node whose own animations name a `view()` timeline, and the store
  is sorted by id instead of searched linearly.
- **The subtree height rescan on removal.** Hiding rows one at a time rescanned the whole child list per
  row. The scan now ends at the first sibling as tall as the child that left.

What is left over the gate (filter, sort, search, page switch, struct3) is spread thin: no function is above
about 4% of the UI thread. It is the per-frame walks and per-row style and layout work of 48,000 scene
nodes; windowing removes it, and nothing short of that or of removing whole-tree walks was found to.
**Owner, 2026-12-23 (#1285):** windowing is accepted for the 8 ms gate. As authored (`windowing="off"`) five probes stay over it.
