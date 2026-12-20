# Node footprint: the per-node byte ledger and the working set at 3 000 rows

Per-record cache-line groups (the 64-byte rule, its gate and what is still above a line): [node-cache-line-groups.md](node-cache-line-groups.md). The per-node total across every owner, fixed and heap, is section 8.

Status: measured and partly fixed, 2026-12-09 (`perf-node-footprint`). Owner rule: judge cache footprint (bytes per
node, cache lines touched per frame), not only milliseconds, and do not be a greedy cup. The benchmark scene
(`samples/guibench`) is untouched; its harness prints three more numbers (below).

## 1. The question

On the Linux box the UI thread of guibench is memory bound: IPC 0.9 to 1.2, L1d 11 to 27 misses per 1 000
instructions, LLC 1.4 at 1 000 rows rising to 1.5 to 3.0 at 3 000, dTLB 1.2 rising to 1.0 to 2.8. The working set
outgrows the cache with the row count. The number people quote, "11 870 resident bytes per node" (RSS over node
count at 1 000 rows), does not say whose bytes they are, so the first job was a ledger.

## 2. Method

| Tool | What it gives |
|---|---|
| `node_ledger_probe` (`tests/benchmarks/memory`, CTest `node_ledger`) | `sizeof` of every per-node record; fails when a budgeted record grows (Node 64, old engine node 448 in seven groups, retained core 64, retained aux 320, style view 64, PaintData 56) |
| `tools/bench/linux_heap` (`heap.c`, `report.py`) | live heap by call stack; new here: `SIGUSR1` writes the live blocks to `$HEAP_SNAP` and `report.py --live` ranks by live bytes, so the ledger is read at rest, not at the allocation peak |
| `guibench` harness | `bench-memory` (at rest) now also prints `old_arena_live`, `old_arena_chunks`, `old_arena_huge` (`ui::layout::old-engine arena stats()`); `bench-arena` after each scenario; `GUIBENCH_SNAPSHOT=1` raises `SIGUSR1` right after `bench-memory` |
| `perf stat -t <ui thread>` | the UI thread alone: counters are per thread, so the rasterizer threads that share the pinned core are not in them |

```bash
# L: ledger by owner at rest (copy the binary first; LD_PRELOAD goes after xvfb-run, not before it)
cc -O1 -g -fno-omit-frame-pointer -shared -fPIC -o libheap.so tools/bench/linux_heap/heap.c -ldl -lpthread
GUIBENCH_SNAPSHOT=1 xvfb-run -a -s "-screen 0 1280x800x24" env HEAP_SNAP=live.heap HEAP_OUT=/dev/null \
  LD_PRELOAD=$PWD/libheap.so taskset -c 2 ./guibench --rows 3000 --bench 1 --bench-only idle
python3 tools/bench/linux_heap/report.py live.heap 40 --live
# L: UI-thread counters of one scenario (start it, wait for "bench-begin", attach for 5 s)
sudo perf stat -x, -e cycles,instructions,L1-dcache-load-misses,LLC-load-misses,dTLB-load-misses -t <pid> sleep 5
```

## 3. The ledger

### 3.1 Records (bytes, `node_ledger_probe`, GCC 15, Release)

| Owner | Record | Bytes | Per node of the scene |
|---|---|---|---|
| `ui::Node` | core, one line | 64 | every node |
| `NodeParts` | identity slot (64 in the block), decor 64, placement 40, scroll 60, scroll-fx 64, metadata 40 | 64 to 192 | 1.44 allocations per node |
| `PaintData` | core 56, text block 64 (lazy) | 56 | text nodes |
| old engine | the pre-ADR-143 layout node (seven 64-byte groups, `the old node-roles note` before it was removed in slice 8; was 416 in one object) | 448 | one per laid-out node |
| Retained layout | core 64 + aux 320 (walk, box, text, style, lists, one line each) | 384 | one per laid-out node |
| Style tree | `StyleNode` view 64, `StyleLinks` 48 (non-leaf), `ComputedStyle` 16 (+1 flag), slot table about 49 in eight arrays | about 180 | every node |
| Layout read model | `LayoutBox` 48, subtree count 4, index | 80 | every node |

### 3.2 Live heap by owner: the slope from 1 000 to 3 000 rows

Two snapshots at rest, 16 391 and 48 391 nodes, difference over 32 000 nodes. Peak and live differ a lot here
(the first layout builds an old engine node and a retained node for every row, parking frees them afterwards), which is why
the ledger is read from a live snapshot.

| Owner (first Tessera frame) | Before, B/node | After, B/node | Share before |
|---|---|---|---|
| `facebook::old engine::detail::allocateNode` (node arena) | 393 | 66 | 24 percent |
| `NodeParts::store` (identity and slot blocks) | 156 | 156 | 9.5 |
| paint-side tables and caches (`ui::paint::`) | 126 | 126 | 7.7 |
| `SceneStyleTree::build_node` and `add_slot`, `reconcile_parent` | 193 | 193 | 11.7 |
| `mount_child<OverviewPage>` (the app's component state, benchmark data) | 92 | 92 | 5.6 |
| `AppHost::publish_layout` (the read model's boxes) | 80 | 80 | 4.9 |
| `ui::Node` itself (`make_unique`) | 64 | 64 | 3.9 |
| `ComputedStyle::reserve_for_set`, `StyleBridge::sync_node`, `LayoutScheduler::update`, `SlotIndex::reserve`, text-fit cache, other style tables | 266 | 266 | 16 |
| `RetainedNodePool::acquire` | 48 | 48 | 2.9 |
| everything else listed (below 40 each, and 40 of unattributed library stacks) | 224 | 224 | 14 |
| **Total tracked** | **1 643** | **1 312** | |

Resident bytes per node is a ratio of a large constant to a small slope. Heap in use (mallinfo) at 100 rows is 78 MiB
and the resident set 151 MiB before a single row exists (Vulkan device, llvmpipe's JIT, fonts, the glyph atlas, the
stylesheet); the slope is about 2.2 KB of heap and 2.3 KB of resident set per node. So "11 870 bytes per node" at
1 000 rows is 80 percent fixed cost and 20 percent nodes, and it falls to 5 560 at 3 000 rows by itself.

The biggest single item was not a record but holes: 6 658 live old engine nodes (2.9 MB) sat in ten 2 MB huge-page chunks
(21 MB). The first layout builds every row; parking then frees the row contents and keeps one node per row, so the
survivors are spread one per row across every chunk and none can be returned.

## 4. What changed

1. **Old engine arena: lowest chunk first** (patch 12, `the old fork's PATCHES.md`, removed in slice 8). Allocation took the
   chunk that was freed last; it now takes the lowest-addressed chunk with a free slot, tracked in an ordered set, so
   live nodes pack into few chunks. `nodePrefersLowerSlot(node)` says whether a new node would land lower than
   `node`.
2. **Compaction of the retained layout tree** (`src/ui/layout/layout_retained_compact.cpp`). When the arena is
   mostly holes (more than half the slots of at least two huge chunks free) the pass after parking re-creates each
   node that would land lower: `YGNodeClone`, swap it into the parent's child list, re-own its children, finalize the
   old node. The clone carries style, layout, caches, flags, context and callbacks, so nothing is recomputed; a
   32-pass cooldown keeps a tree it cannot improve from being walked every frame. Tests:
   `layout_retained_compact_tests` (1 500 rows of 14 children, parked except the last twenty: 8 chunks to 2, boxes
   equal to a from-scratch layout before, after and through eight wake and park rounds, nodes with children moved),
   `the old arena tests` (a new node never takes the highest chunk while a lower one has a hole).
3. **Exact display:contents count** (patch 13). The owner's count was kept on insert and remove only, so a style
   rebuilt on an attached child left it stale. It now follows `YGNodeStyleSetDisplay` and `YGNodeCopyStyle`, which lets
   the layout iterator and `cleanupContentsNodesRecursively` skip reading each child's display (a cache line per
   child, several times per pass over a 3 000-row list) when it is zero. Test: `the old contents-count tests` (an
   in-place flip lays out like the tree built with the display set first, both ways, and through a style copy).
4. Tooling: the heap snapshot, `old-engine arena stats`, the harness lines and `node_ledger_probe`.

## 5. Results

Linux box, GCC 15 Release with `-g -fno-omit-frame-pointer`, `taskset -c 2`, shared machine (load 6 to 16 during
the runs), medians of three alternating runs with the spread in brackets. "Before" is `origin/perf-scale-with-rows`
with the harness lines only; "after" adds the changes above.

### 5.1 Memory at rest (`bench-memory`, no profiler)

| Rows | Metric | Before | After |
|---|---|---|---|
| 1 000 | old engine chunks (huge) for 2 658 live nodes | 7 (4) | 4 (1) |
| 1 000 | heap in use, MiB | 112.4 | 100.3 |
| 1 000 | resident set, MiB | 185.6 [185.5-185.7] | 180.0 [179.9-180.1] |
| 3 000 | old engine chunks (huge) for 6 658 live nodes | 13 (10) | 5 (2) |
| 3 000 | heap in use, MiB | 179.6 | 147.4 |
| 3 000 | resident set, MiB | 256.4 [256.3-256.6] | 240.9 [240.8-241.1] |
| 1 000 to 3 000 | heap slope, bytes per node | 2 201 | 1 541 |
| 1 000 to 3 000 | resident slope, bytes per node | 2 320 | 1 996 |

After a scroll scenario the arena stays at 5 chunks (2 huge) for 7 003 live nodes.

### 5.2 UI-thread counters (`perf stat -t`, 5 s window, median of three [min-max])

Misses are per 1 000 instructions. The instruction count of a window is not constant (the benchmark loops as fast
as it can), so read the rates.

| Rows | Scenario | IPC before | IPC after | dTLB before | dTLB after | L1d before | L1d after | LLC before | LLC after |
|---|---|---|---|---|---|---|---|---|---|
| 1 000 | filter | 1.18 | 1.18 | 1.09 | 1.06 | 16.5 | 16.8 | 1.68 | 1.72 |
| 1 000 | search | 1.19 | 1.15 | 0.72 | 0.71 | 12.5 | 12.0 | 1.65 | 1.71 |
| 1 000 | sort | 1.17 | 1.21 | 1.05 | 0.96 | 18.4 | 18.0 | 1.65 | 1.47 |
| 1 000 | scroll | 1.20 | 1.24 | 0.81 | 0.72 | 15.7 | 15.3 | 1.14 | 1.06 |
| 1 000 | hover | 1.14 | 1.13 | 0.58 | 0.56 | 14.5 | 14.1 | 0.45 | 0.58 |
| 3 000 | filter | 1.14 | 1.15 | 2.21 | 1.81 | 17.9 | 17.4 | 1.74 | 2.09 |
| 3 000 | search | 1.17 | 1.19 | 1.07 | 1.06 | 11.8 | 12.1 | 1.94 | 1.92 |
| 3 000 | sort | 1.07 | 1.13 | 2.56 | 1.90 | 21.9 | 21.1 | 2.46 | 2.50 |
| 3 000 | scroll | 1.13 | 1.20 | 1.74 | 1.08 | 18.3 | 17.7 | 1.85 | 1.64 |
| 3 000 | hover | 0.98 | 0.98 | 0.60 | 0.59 | 14.5 | 14.6 | 1.54 | 1.54 |

The dTLB rate at 3 000 rows falls 38 percent on scroll, 26 on sort and 18 on filter (fewer 2 MB pages hold the live
nodes, so a pass touches fewer translations), and IPC rises 0.06 to 0.07 where it fell. The LLC rate does not move:
the remaining misses are the old engine flex-loop revisit of 3 000 cached children and the walks over scene nodes, which this
change does not shorten. Hover and search do not touch the old engine much and are unchanged, as they should be.

### 5.3 Time (`main_cpu_median_ms`, `bench-isolated.sh --bench 20`, median of four runs at 1 000 and three at 3 000)

Unchanged inside the noise: at 3 000 rows filter 38.5 to 37.7, sort 23.7 to 23.2, search 31.0 to 31.5, scroll 1.83 to
1.80, hover 0.45 to 0.46, idle 1.15 to 1.15; at 1 000 rows filter 14.3 to 14.0, sort 10.3 to 10.2, search 13.8 to 14.0,
scroll 1.54 to 1.40, hover 0.46 to 0.47. This change moves memory, not instructions.

## 6. Ranked, not done

Ranked by bytes per node times nodes touched per frame, with the reason each was left.

1. **Born-parked rows (done, [born-parked-rows.md](born-parked-rows.md), ADR-125).** The peak was what cost: the first
   layout built an old engine node (416 B) and a retained node (384 B) for all 48 391 nodes, then parking freed about 86 percent.
   A row that was never laid out now parks before it is styled; the old engine peak at 3 000 rows is 6 703 nodes, not 48 904.
2. **The old engine's flex loop over 3 000 cached children**: done, the old vendored fork patch 14 ([ADR-096](../../decisions/README.md), "Patch 14"; results in section 7). A dirty container whose dirty children are size-stable keeps its last pass and lays out only those children. What it does not cover (auto-height rows, wrap, a row-direction parent, percentages) still runs the full loop.
3. **old engine node size** (416): the style value pool (40) and the measurement cache (60 inline) are the candidates;
   each byte is multiplied by the peak count. A small patch, about 16 bytes, not worth the risk next to item 2.
4. **`NodeParts` and `Node` allocations** (156 plus 64 B/node, 1.44 allocations per node, 16 bytes of malloc header
   each, nodes and slots scattered): a size-class slab for one- and two-line blocks, or the identity slot adjacent to its
   node, which the cache-lines note names as the follow-up. About 40 B/node and sequential reads for the walks.
   Measured 2026-12-12 (`performance-audit-2026-12.md` §8, Phase 2 investigation): on the bulk-built 12 000-node
   benchmark scene, pointer distances in DFS order are median 4 cache lines (core to its parts block) and 7 lines
   (neighbouring nodes' parts), p99 4–7 — glibc's build-time tcache burst already packs them, so neither the slab
   nor fusion has a chase to win on a build-once tree. The slab additionally repeats this tree's two documented
   chunk-retention failures (RetainedNodePool v1, the old engine arena compaction) for at most 40 B/node. Churn re-measure
   (same day): after two detach/reattach rounds over the widest parents plus a 6 000-node allocation scramble,
   core-to-parts stays at median/p90/p99 = 4 lines (the within-node distance never moves — a block travels with
   its node), while neighbour-to-neighbour parts distance grows only in the tail (p90 7 → 125 lines, mean 27 → 76;
   median unchanged at 7). Neither fusion nor a creation-order slab repairs tail scatter after churn; only a
   tree-order compaction pass would, and its prize is confined to the churn tail. **Closed 2026-12-12**: no slab,
   no fusion. Fusion (128 B `[core | identity]`, A1 shape in the audit investigation) remains available only if
   allocation count (2→1) or `ident()` address stability is ever wanted for its own sake.
5. **Style tree** (193 B/node at rest): `SlotTable` keeps eight parallel arrays and a child list per slot that the
   `StyleLinks` child list duplicates; `parent_` could be 32-bit. About 40 B/node.
6. **`RetainedAux`** (320): the text, style and lists groups are used by text nodes and containers only; at rest only
   the visible rows are retained, so it matters at the peak and in a page switch, not in the steady state.
7. **Read model** (80 B/node) and **`SlotIndex`** (16-byte cells that could be 8).

## 7. Item 2 done: a dirty parent keeps its pass (patch 14)

Same machine, build and method as section 5 (GCC 15 Release `-g -fno-omit-frame-pointer`, `taskset -c 2`, shared box). Baseline is
`origin/perf-node-footprint` (#1573); "after" adds patch 14. The table-body container of the Messages page holds 3 000
`display: contents` component wrappers around 52 px rows, and the scroll wakes and parks a few dozen rows a frame (73 nodes dirtied), which
dirtied the body every frame; the pass now touches the dirty rows and nothing else (per frame, cached layouts of the
body's children fall from 3 080 to 5 and cached measures from 3 194 to 118; `layout_computed` is unchanged, the
dirty rows are still laid out). Rules and limits: ADR-096, "Patch 14"; tests: `the old clean-children tests` (visit counts, the
cases that must not skip, 60 randomized edit sequences against a layout built from scratch, with and without
`display: contents` wrappers).

### 7.1 Time (`main_cpu_median_ms`, `bench-isolated.sh --bench 20`, median of three alternating runs [min-max])

| Rows | Scenario | main before | main after | settled before | settled after |
|---|---|---|---|---|---|
| 1000 | filter | 15.80 [15.69-15.89] | 14.25 [14.21-14.38] | 18.56 | 16.98 |
| 1000 | search | 17.60 [17.47-17.69] | 17.56 [17.33-17.69] | 20.36 | 20.31 |
| 1000 | sort | 13.22 [13.15-13.37] | 11.75 [11.46-11.78] | 15.93 | 14.44 |
| 1000 | scroll | 1.58 [1.57-1.66] | 1.60 [1.60-1.69] | 12.79 | 11.17 |
| 1000 | hover | 1.43 [1.42-1.46] | 1.43 [1.41-1.51] | 4.09 | 4.11 |
| 1000 | idle | 1.45 [1.43-1.46] | 1.43 [1.42-1.45] | 4.21 | 4.10 |
| 3000 | filter | 43.47 [42.94-44.04] | 38.02 [37.86-38.85] | 46.24 | 40.75 |
| 3000 | search | 42.18 [41.65-42.54] | 41.58 [41.48-41.72] | 44.98 | 44.35 |
| 3000 | sort | 33.03 [31.86-33.11] | 27.60 [27.02-27.62] | 35.78 | 30.36 |
| 3000 | scroll | 1.63 [1.60-1.67] | 1.60 [1.51-1.69] | 17.73 | 12.88 |
| 3000 | hover | 1.45 [1.29-1.46] | 1.42 [1.33-1.46] | 4.14 | 4.11 |
| 3000 | idle | 1.45 [1.19-1.48] | 1.45 [1.14-1.45] | 4.20 | 4.15 |

Filter and sort at 3 000 rows fall 13 and 16 percent, and the settled scroll (the frames after the input stops, which
section 5 of [perf-scale-with-rows.md](perf-scale-with-rows.md) charged +7.5 ms for 2 000 more rows) goes from 17.73 to
12.88 ms: its slope over the 1 000-row figure falls from +4.9 to +1.7 ms. Search, hover and idle are unchanged, as they
should be; first-frame scroll (1.6 ms) is dominated by input and paint. The box was shared (load 7 to 15, my own build
paused), so read the direction and the spread, not the second decimal.

### 7.2 UI-thread counters per iteration (`perf stat -t`, runs of 10 and 110 iterations, (110 - 10) / 100, median of two)

Fixed work instead of a fixed window, so instructions and LLC misses are comparable in absolute terms; misses per
1 000 instructions are for the L1d and dTLB.

| Rows | Scenario | Minstr before | Minstr after | IPC before | IPC after | LLC k before | LLC k after | L1d /ki before | L1d /ki after | dTLB /ki before | dTLB /ki after |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 1000 | filter | 54.84 | 47.83 | 1.19 | 1.14 | 84.8 | 126.3 | 17.0 | 19.9 | 1.06 | 1.38 |
| 1000 | search | 58.55 | 47.96 | 1.22 | 1.22 | 90.6 | 81.4 | 21.6 | 13.8 | 0.86 | 0.80 |
| 1000 | sort | 53.99 | 46.66 | 1.21 | 1.14 | 121.8 | 101.1 | 18.4 | 18.4 | 1.05 | 1.18 |
| 1000 | scroll | 39.95 | 31.41 | 1.23 | 1.15 | 63.7 | 57.1 | 15.7 | 15.1 | 0.80 | 0.93 |
| 1000 | hover | 11.84 | 11.47 | 1.09 | 0.98 | 18.3 | 19.3 | 14.4 | 14.1 | 0.59 | 0.58 |
| 3000 | filter | 138.87 | 122.46 | 1.10 | 1.09 | 339.7 | 310.6 | 21.0 | 22.7 | 1.82 | 2.11 |
| 3000 | search | 118.07 | 114.29 | 1.18 | 1.14 | 272.7 | 221.5 | 16.7 | 17.2 | 1.12 | 1.12 |
| 3000 | sort | 110.69 | 101.33 | 1.12 | 1.03 | 296.5 | 266.9 | 21.3 | 25.6 | 1.94 | 2.37 |
| 3000 | scroll | 68.97 | 33.83 | 0.98 | 1.13 | 139.3 | 70.6 | 25.0 | 16.2 | 1.15 | 1.77 |
| 3000 | hover | 24.21 | 11.61 | 1.16 | 1.42 | 54.5 | 18.6 | 37.9 | 14.4 | 0.91 | 0.58 |

At 3 000 rows a scroll iteration executes half the instructions (69 to 34 M) and takes half the LLC misses (139 k to
71 k). Filter, search and sort lose 3 to 12 percent of their instructions and 9 to 19 percent of their LLC misses at 3 000
rows; at 1 000 rows the per-iteration differences are inside the noise of this method (the 1 000-row filter LLC figure
moves the wrong way and is one pair of runs against another). The per-instruction rates of a scenario that removed
low-miss instructions can rise while the totals fall, which is what several rows show.

### 7.3 Memory

Unchanged, as it must be (no node is created or freed by the patch): at 3 000 rows 48 391 scene nodes, 6 658 live the old engine
nodes in 5 chunks (2 huge), heap in use 147.37 MiB, resident 240.6 to 241.0 MiB before and 240.7 to 240.9 after; at 1 000
rows 2 658 live old engine nodes, 100.34 MiB, 179.9 to 180.3 MiB. The old engine node stays 416 bytes (`node_ledger`): the two dirty-reason
flags and the inexact-call flag are bits in existing words. The peak at the first layout (an old-engine and a retained node for
all 48 391 nodes) is item 1 and is untouched.

## 8. The per-node total across every owner (issue #1581)

One table that adds every owner of a scene node, split into the **fixed part** (the records, `sizeof`, ratcheted by
`node_ledger_probe`) and the **heap part** (live bytes behind pointers, measured with the heap profiler), and marks
which owners exist only for a realized node. Measured 2026-12-10 on the Linux box, GCC 15 Release,
`-g -fno-omit-frame-pointer`, guibench at 1 000 and 3 000 rows through `tools/bench/linux_heap` (the recipe in
section 2), snapshot at rest.

### 8.1 Realized and parked

Rows are born parked since ADR-125 (`born-parked-rows.md`), so a node of the scene is not a node of the layout:

| Rows | Scene nodes | Realized (live) nodes | Share realized | old engine nodes live |
|---|---|---|---|---|
| 1 000 | 16 391 | 2 657 | 16.2 percent | 2 703 |
| 3 000 | 48 391 | 6 657 | 13.8 percent | 6 703 |
| added by 2 000 rows | 32 000 | 4 000 | 12.5 percent | 4 000 |

Every fixed number below is per node *that has the owner*. A per-scene-node slope divides by 32 000, a per-realized-node
slope by 4 000.

### 8.2 The table

Fixed part from `node_ledger_probe` (the new `node_*` rows, ceilings in the probe). Heap part: live bytes at rest
by the first `tessera::`/the old engine frame of the allocating stack, difference between the two snapshots, divided as stated.

| Owner | Fixed record (bytes) | Exists for | Live heap slope per added scene node | Per added realized node |
|---|---|---|---|---|
| `ui::Node` | 64 | every node | 64 of the 196 under `(none)`; the rest is the benchmark app's own state (`OrderLine::apply_state`, `OverviewPage::apply_state`), not the engine | |
| `NodeParts` slots | identity slot 64, each lazy slot 64 (`node_lazy_slot`) | every node (identity), others on first write | 156 (`NodeParts::store`: the identity slot plus 92 bytes of lazy slots per node) | |
| Style tree | `StyleNode` 64 + `ComputedStyle` 16 + flag 1 + slot table 53 = 134 | realized only | 44 (`build_node` 14, `add_slot` 11, other `style::` 15, `SlotTable::find` 4) | 352 |
| Read model | `LayoutBox` 48 + subtree count 4 = 52 | every placed node | 10 to 22 (`layout_frame`, `update_retained_boxes`) | 80 to 180 |
| old engine node | 448 (seven groups) | realized only | 66 (`allocateNode`; 448 x 12.5 percent = 56, the rest is chunk slack) | 525 |
| Retained layout | core 64 + aux 320 = 384 | realized only | 48 (`RetainedNodePool::acquire`; 384 x 12.5 percent = 48 exactly) | 385 |
| Retained heap | child lists, box ranges | realized only | 25 (`layout::detail::`) | 200 |
| `PaintData` and paint tables | 56 (+ 64 text block) | text and image nodes | 43 (`set_paint_data` 20, `paint::` 23) | 340 |
| Child list heap | 16 inline in `Node` | every node with children | 9 (`ChildList::push_back`) | |
| **Total tracked** | | | **641** | |

Fixed totals the probe now ratchets (`budgeted` rows, ceilings equal to today's values):

| Row | Bytes | Meaning |
|---|---|---|
| `node_scene_fixed` | 128 | `Node` 64 + identity slot 64: a plain node, two allocations |
| `node_style_tree_fixed` | 134 | `StyleNode` + `ComputedStyle` and flag + slot table arrays |
| `node_read_model_fixed` | 52 | `LayoutBox` + subtree count |
| **`node_fixed_every_node`** | **314** | what a node holds before it is realized |
| `node_fixed_realized_extra` | 832 | the old engine 448 + retained 384: freed when a subtree parks, absent for a born-parked row |
| **`node_fixed_realized_total`** | **1 146** | a realized leaf, fixed part only |

### 8.3 Reading it

- A realized node costs about 1 146 fixed bytes plus its heap share; a parked node costs the 128 of the scene
  at least, and up to the 314 of `node_fixed_every_node` if it still holds a style slot. With 12.5 percent of added nodes realized, the layout owners (the old engine,
  retained: 114 bytes per scene node) are the same order as the scene owners (Node and parts: 220), and the style tree is
  the third.
- The slope 641 bytes per scene node is below the fixed total of a realized node because most nodes never get the layout
  owners: **born-parked rows are the largest single saving of the ledger**, and the ratchet is what keeps the node and
  parts side from growing back (a regression in `ui::Node` or the identity slot is paid by all 48 391 nodes, one in the
  old engine node by only 6 657).
- The fixed part reproduces the heap part where both are known: retained 384 x 12.5 percent = 48 measured 48; the old engine
  448 x 12.5 percent = 56 measured 66 (arena slack: 5 chunks, 2 huge, for 6 703 live nodes). The style tree is measured
  above its fixed part (44 per scene node against 134 x 12.5 percent = 17), which says its heap (slot arrays growing by
  doubling, `StyleLinks`) is larger than its records; that is the next owner worth a look.
- Not in the table: the benchmark app's own state (about 130 bytes per node under `(none)`), the glyph atlas, the
  Vulkan pipelines and the tens of MB that exist before a node does (section 3.2).

### 8.4 Not measured

- Heap by owner of a *parked* subtree after it was realized once (the first layout builds every row, parking frees it);
  the snapshots are at rest with rows born parked, so the transient is not in the table.
- Per-owner slopes below 4 bytes per scene node, and stacks whose first frames are the app's own code (they are grouped under `(none)`).
- A single-owner split of the `style::` rows: the grouping is by first frame and the list above is the dominant five.
