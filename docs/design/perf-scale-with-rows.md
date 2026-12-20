# Interaction cost independent of off-screen rows (2026-12-09, `perf-scale-with-rows`)

Status: measured findings and the changes they led to; the decision record is
[ADR-123](../../decisions/ADR-123-interaction-cost-independent-of-off-screen-rows.md). This note
continues [perf-adr-085-089-baseline.md](perf-adr-085-089-baseline.md) and
[performance-findings.md](performance-findings.md) (the allocation pass that came just before is in its
section 3.5).

## 1. What was measured

`samples/guibench` (the gui-bench "app" scenario: 1 000 or 3 000 real, non-virtualized table rows and
message cards; the benchmark scene is not touched by this work), Linux box, Release with
`-g -fno-omit-frame-pointer`, GCC 15, lavapipe, UI thread pinned to one core by
`samples/guibench/bench-isolated.sh`, `--bench 20`. The numbers are `main_cpu_median_ms` of the UI
thread (the first frame of an interaction) and `settled_cpu_median_ms` (every frame until the scene is
quiet). Profiles are `perf record --call-graph fp -D <startup>` of one scenario at both sizes, read as
samples per iteration, so a function that grows from 1 000 to 3 000 rows shows as a larger number
rather than a larger share.

## 2. Before and after (ms of UI-thread CPU, first frame)

| scenario | before 1000 | before 3000 | slope | after 1000 | after 3000 | slope |
|---|---:|---:|---:|---:|---:|---:|
| idle | 1.19 | 1.20 | +0.01 | 1.18 | 1.16 | +-0.02 |
| menu | 1.99 | 3.10 | +1.11 | 1.55 | 1.81 | +0.26 |
| compare | 3.24 | 4.41 | +1.17 | 2.82 | 3.06 | +0.24 |
| filter | 14.33 | 38.25 | +23.92 | 14.40 | 38.58 | +24.17 |
| sort | 10.22 | 23.56 | +13.34 | 10.37 | 23.75 | +13.38 |
| search | 13.81 | 31.26 | +17.45 | 13.81 | 31.14 | +17.34 |
| segment | 2.63 | 2.81 | +0.18 | 2.62 | 2.79 | +0.17 |
| page-messages | 12.79 | 32.85 | +20.06 | 12.66 | 32.98 | +20.31 |
| live-tick | 0.46 | 0.52 | +0.06 | 0.47 | 0.51 | +0.04 |
| hover | 0.52 | 0.73 | +0.21 | 0.44 | 0.47 | +0.03 |
| scroll | 2.36 | 5.35 | +2.99 | 1.37 | 1.82 | +0.45 |
| struct3 | 2.49 | 5.26 | +2.77 | 2.26 | 4.16 | +1.91 |

Settled (all frames of the interaction):

| scenario | before 1000 | before 3000 | after 1000 | after 3000 |
|---|---:|---:|---:|---:|
| idle | 3.42 | 3.37 | 3.42 | 3.28 |
| menu | 4.19 | 5.25 | 3.74 | 3.91 |
| compare | 5.37 | 6.56 | 4.92 | 5.14 |
| filter | 16.44 | 40.47 | 16.52 | 40.67 |
| sort | 12.35 | 25.80 | 12.52 | 25.86 |
| search | 15.90 | 33.42 | 15.86 | 33.25 |
| segment | 4.45 | 4.59 | 4.43 | 4.58 |
| page-messages | 14.69 | 34.78 | 14.53 | 34.84 |
| live-tick | 1.16 | 1.28 | 1.15 | 1.19 |
| hover | 1.21 | 1.45 | 1.11 | 1.17 |
| scroll | 10.96 | 24.27 | 8.68 | 16.15 |
| struct3 | 5.17 | 10.33 | 3.98 | 6.31 |

"slope" is the cost of the 2 000 extra rows. Hover, menu, compare and idle no longer depend on them
(hover +0.21 to +0.03, menu +1.11 to +0.26, compare +1.17 to +0.24), scroll lost 85 percent of its slope
(+2.99 to +0.45) and its settled cost fell from 24.3 to 16.2 ms at 3 000 rows, and the three-node
structural change (`struct3`) from 5.26 to 4.16. Filter, sort, search and the page switch are
unchanged: they rebuild or restyle thousands of rows, which is O(changed rows) work (section 5).

Hardware counters of the UI thread during `scroll` (`perf stat -t <tid>`, 6 s window, the same binary):

| rows | IPC | L1d miss per kinstr | LLC miss per kinstr | dTLB miss per kinstr |
|---:|---:|---:|---:|---:|
| 1 000 | 0.70 | 19.2 | 2.1 | 1.1 |
| 3 000 | 0.68 | 20.8 | 2.7 | 1.8 |

## 3. What still walked every node, and what replaced it

| Walk | Cost it had | Now | Test |
|---|---|---|---|
| `advance_scroll_animations`, `advance_scroll_motions`, `advance_scrollbars_activity` (three whole-tree walks of `children()`, parked rows included, on every frame while a thumb fades or a smooth scroll runs: a pointer move over a scroller starts them) | 22 percent of a hover frame at 3 000 rows; 15 of 42 ms of a settled scroll | the host steps the registered scroll containers only (`scroll_registry`, section 4.1): two nodes in a scene of 6 000 | `scroll_registry_tests` |
| `InputRouter::set_hover` / `clear_hover` / `clear_active`: `find_node_in` by id from the root to resolve the previous target, on every pointer move that changed the hovered element | O(nodes) per move | O(1) while the scene's identity epoch has not moved; the id search remains for a changed scene | `input_router_hover_target_tests` |
| `Node::hit_test_local` over the children of a table body, from the last row backwards, twice per pointer move (the router and the scrollbar hover) | up to 3 000 row asks | binary search of the wide parent's vertical index (`hit_test_indexed`), the same answer as the scan | `scene_hit_test_prune_tests` (a 300-row parent against the reference scan) |
| `UpdateScheduler::tick`, `sync_layout`, `run_idle` (a ticket per mounted component, 3 000+ tickets, almost none with a hook) and an order-preserving `vector::erase` per detach | 0.08 to 0.13 ms per frame; O(n squared) page teardown | per-hook lists rebuilt after an attach or detach; detach leaves a hole compacted once | `update_scheduler_tests` |
| `Dormancy::update` (the content-visibility walk after a restyle or a scroll) visited every row and probed the entry table for each parked one | 1.6 ms at 3 000 rows in menu and compare, 3.8 ms in scroll | a wide parent is walked through its vertical index (section 4.2) | `dormancy_tests` (a pruned pass against a walk of every row) |

## 4. The two mechanisms

### 4.1 The scroll registry

`include/tessera/ui/scene/scroll_registry.hpp`. A thread-local list of the nodes that can hold scroll
activity: a node joins when it becomes scrollable or gets a smooth-scroll target, a visible thumb or a
motion, and leaves when it dies (the `Node` destructor) or when the frame finds it neither scrollable
nor active. `collect_under(root, out)` snapshots the ones under a root. The old whole-tree functions
stay for tests and tools; the host calls the `std::span` overloads. One behaviour is kept on purpose: a
scroller inside a parked row is still stepped, as before (the old walks used `children()`).

### 4.2 The wide-parent dormancy walk

A parent with at least `kWideChildren` (64) children keeps a vertical index of its children's painted
boxes (`wide_children.hpp`). `Dormancy::Walk::visit_wide` uses it once a pass has seen every child: that
pass records, per wide parent, the children that were not *quiet* (a node is quiet when it is parked or
holds no awake `auto` node below it) and the structure-journal cursor taken after the pass's own parks and
wakes. The next pass visits only the children inside the scrollport window (binary search), the ones
that were awake, the dirty and pinned ones, and the ones a restyle touched, and proves the rest unchanged
because the journal shows no insert or remove under that parent since the cursor and the restyle that ran
just before is exact (the patched selector tree's sets, at most 4 096). Everything the proof does not cover
walks every child as before: an unknown restyle (a rebuilt tree), a restyled ancestor, a journal window
that moved past the cursor, a changed child count, and one forced pass per 4 096 (which also refreshes the
parked rows' entries, the reason a skipped row cannot expire). A pass that follows no restyle (a scroll)
is exact with nothing restyled.

## 5. What is left, and why

* **Scroll, settled: +7.5 ms at 3 000 rows.** Each frame of a smooth scroll wakes and parks a few rows, which
  dirties the table in the old engine; the old engine re-visits the 3 000 children (cached) and `update_retained_boxes` and
  the read model's index sort walk the list again. The profile puts it in `computeFlexBasisForChildren`,
  `cleanupContentsNodesRecursively`, `rebuild_into` and `LayoutReadModel::rebuild_index`. The fix belongs in
  the old engine fork (ADR-096): a child whose box cannot change (a fixed-height row) must not make its parent
  re-run the flex loop. Not attempted here.
* **Filter, sort, search, page switch (23.9, 13.3, 17.5, 20.1 ms of slope).** These change thousands of
  rows: the style tree is patched or rebuilt, the layout input is refilled and the old engine re-lays out the
  new boxes (`layout_computed` about 1 700 of 3 000 rows on a page switch). That is O(changed rows), not a
  walk of unchanged ones. The page switch profile at 3 000 rows (about 47 ms profiled): layout 17 (the old engine 7, retained
  sync 8), style sync 8, `fill_layout_input` 5, `DiffingStyleProvider::prune` 5, style tree rebuild and
  retire 3.6, `forget_subtree` 1.8. Teardown of the leaving page (retained `forget_subtree`, the style tree
  retire, ticket detach, which is now O(1)) is under 15 percent of it; the rest is building and styling the
  entering page. A batched retire of a removed subtree is the next step if the page switch matters.
* **Idle: 1.2 ms is harness.** `WindowHost::run(max_frames)` is the forced-frame mode (`--frames N`):
  every call marks the loop render-dirty, so an "idle" bench iteration paints the 1 371 visible nodes
  from the paint cache and presents (`paint_pass=3`, `paint_nodes=1371` in the counters, with zero
  style, layout and dirty-node work). A static UI under `run(0)` idles with zero presents
  ([activity-and-idle.md](activity-and-idle.md)); the forced frame is flat from 1 000 to 3 000 rows.

## 6. The window path (why `window_fallback_small=7`)

The seven counts are seven *small* generated lists of the Overview page (navigation, segments, status
chips, bars, sparklines, each under the 64-item threshold of ADR-087, `kWindowedListThreshold`): a list
that short is cheaper realized than windowed, and the threshold is not lowered. The orders table and the
messages feed carry `windowing="off"` in the benchmark scene (the spec asks for real rows), so they never
enter the window path and count no fallback. Parking works for them: `.orow` and `.message` rows declare
`content-visibility: auto` in `table.css`, rows outside the scrollport plus one scrollport on each side are
parked (`Node::park`) and cost one node each, and the paint pass culls through the wide parent's index
(`paint_culled_nodes` of 9 000 in the idle counters). What this work removed is the per-frame walks that
still visited the parked rows themselves.

## 7. Reproducing

```text
# L: build in a new directory (the source tree may be shared)
cmake --preset release -DTESSERA_SOURCE_DIR=<checkout> -DCMAKE_CXX_FLAGS="-g -fno-omit-frame-pointer"
ninja guibench
# L: the table (VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json, GUIBENCH=<binary>)
xvfb-run -a -s "-screen 0 1280x800x24" samples/guibench/bench-isolated.sh --rows 3000 --bench 20
# L: a profile of one scenario (copy the binary first: perf resolves symbols at report time)
perf record -D 2500 -F 4000 --call-graph fp -- taskset -c 5 ./guibench --rows 3000 --bench 400 --bench-only scroll
```
