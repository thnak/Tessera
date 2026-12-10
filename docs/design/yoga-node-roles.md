# The roles of a Yoga node (patch 16)

Status: slice 1 (roles) and slice 2 (hot and cold groups, measured) are both in this change. Context: [node-cache-line-groups.md](node-cache-line-groups.md)
(the 64-byte rule), [PATCHES.md](../../third_party/yoga/PATCHES.md) patch 16, [ADR-096](../../decisions/ADR-096-yoga-maintained-fork.md).

## 1. Why roles first

`facebook::yoga::Node` was one 416-byte class whose members were touched by name from `CalculateLayout.cpp`, `Node.cpp`,
`CleanChildren.cpp` and `YGNode*.cpp`, and two value classes (`Style` 144 B, `LayoutResults` 168 B) that mixed many
concerns. Before moving any byte for speed, the node is split by **role**: one primary type per header, one
responsibility each, a name that says it, at most 64 bytes, reached through accessors so no call site names a raw field.
Where a role lives (a member, or a line of the arena slot) is then decided in one place.

## 2. The role table

| Role (header) | Bytes | Holds | Written by | Read by |
|---|---|---|---|---|
| `NodeTreeLinks` (`node/role`) | 32 | owner, child vector | insert, remove, replace, clone, splice | every walk; dirty propagation climbs `owner` |
| `NodeDirtyState` | 2 | hasNewLayout, isDirty, styleChanged, childListChanged, descendantTouched, noAbsoluteBelow, alwaysFormsContainingBlock, isReferenceBaseline, sawInexactCall | style/child edits, the layout, the box walk | the clean-children scan, the layout's visit test, the box walk |
| `NodeLayoutResult` | 28 | position (4), dimensions (2), generation | the node's own layout | the embedder, the parent's flex loop |
| `NodeLayoutBox` | 60 | measured size, margin, border, padding results, resolved direction, overflow flag | the node's own layout | the embedder, the parent |
| `NodeFlexState` | 12 | computed flex basis, its generation, flex line index | the parent's flex-basis and line steps | line building, flexing, baseline |
| `NodeMeasureCache` | 60 | last layout call, two inline measurements | the layout when it stores a result | the cache lookup |
| `NodeMeasureStamp` | 8 | config version, last owner direction, fill count | the layout when it stores a result | every entry to the layout |
| `NodeMeasureOverflow` | 8 | pointer to the other 14 measurements (lazy) | the cache writer | the cache lookup |
| `NodeCallbacks` | 24 | measure, baseline, dirtied functions | the embedder | leaf measurement, baseline, dirty marking |
| `NodeContext` | 24 | context pointer, config, node type, display:contents child count | creation, `setConfig`, child edits | config reads (errata, scale, version), child iteration |
| `NodeResolvedSize` | 16 | the style dimensions after min==max folding | `processDimensions` | size resolution of each child |
| `NodeStyleFlex` | 12 | direction, flex-direction, justify, align x3, position type, wrap, overflow, display, box sizing, flex, grow, shrink, basis | `YGNodeStyleSet*` | every visit |
| `NodeStyleSize` | 14 | dimensions, min, max, aspect ratio | `YGNodeStyleSet*` | every visit |
| `NodeStyleBox` | 54 | margin, padding, border (9 handles each) | `YGNodeStyleSet*` | every visit that resolves edges |
| `NodeStyleInsets` | 24 | position insets, gaps | `YGNodeStyleSet*` | relative position, gap resolution |
| `StyleValuePool` | 40 | indexed (fractional or large) values behind the style handles | `YGNodeStyleSet*` | only a handle that is indexed |

No role is above a line, so nothing needed a sub-role. `Style` is the façade over the five style roles and
`LayoutResults` over the layout roles; both keep their method names, and the layout code reads `computedFlexBasis()`,
`generationCount()`, `cachedLayout()` and so on instead of fields. `Node::resetLayout()` replaces `getLayout() = {}` and
`setLayout({})`: it forgets every result and the inexact-call mark but keeps the flex line index, as before.

Gate: `tests/unit/yoga_node_roles_tests.cpp` checks every role with `TESSERA_CACHE_LINE_GROUP` and round-trips every field
through the public accessors, a clone and a reset.

Slice 1 is a pure refactor: in that commit the roles are members of `Node`, so the node is 424 bytes (the 416 plus 8
bytes of padding between roles). Behaviour is byte-identical (all Yoga tests, the randomized clean-children
equivalence, the retained layout tests and goldens pass).

## 3. Slice 2: hot group and cold groups

Placement by access pattern. The node is seven 64-byte groups. Group 0 is the node (`sizeof(Node) == 64`, the
`YGNodeRef` address is its identity); groups 1 to 6 live in parallel arrays of the same 64 KB block of the arena.

| Group | Type | Roles (bytes) | Used | Read by |
|---|---|---|---|---|
| 0, the node address | `NodeHotGroup` | `NodeTreeLinks` 32, `NodeLayoutResult` 28, `NodeDirtyState` 2 | 62 | the clean-children scan and the flex loop's visit of a clean child: one line |
| 1 | `NodeFlexGroup` | `NodeStyleFlex` 12, `NodeStyleSize` 14, `NodeResolvedSize` 16, `NodeFlexState` 12, `NodeMeasureStamp` 8 | 62 | the flex loop for a child it does visit (flex basis, line, sizes), and every entry to the layout (the stamp) |
| 2 | `NodeEdgesGroup` | `NodeStyleBox` 54 | 54 | margin, padding, border resolution |
| 3 | `NodeRareGroup` | `NodeCallbacks` 24, `NodeMeasureOverflow` 8, `NodeStyleInsets` 24 | 56 | leaf measurement, dirty marking, relative position, gaps |
| 4 | `NodeBoxGroup` | `NodeLayoutBox` 60 | 60 | the node's own layout writes it; the embedder reads it |
| 5 | `NodeCacheGroup` | `NodeMeasureCache` 60 | 60 | the cache lookup |
| 6 | `NodeConfigGroup` | `StyleValuePool` 40, `NodeContext` 24 | 64 | config reads, an indexed (fractional) style value |

418 of 448 bytes are data; the other 30 are the padding of the groups. Which fields went in the hot group was chosen
from what the flex loop and the clean-children scan read per child (patch 14 made a clean child cost one read of its
dirty bits, so `NodeDirtyState`, the links, the generation and the computed position and size are what a pass over 3 000
clean rows touches); the style the loop reads for a child it visits is one line (group 1), and the rest is cold.

### 3.1 Address math

A block is 64 KB aligned to 64 KB and holds `kNodeBlockSlots = 65 536 / (7 x 64) = 146` slots of each group in seven
arrays, group k's array starting `kNodeGroupStride = 146 x 64 = 9 344` bytes after the previous one (7 x 9 344 = 65 408,
128 bytes spare). Node n is slot i of array 0, so its group k is at

```text
n + k * 9344          (constant offset; same block, same slot index; no table, no chunk lookup)
```

A small arena chunk is one block, a huge chunk (2 MB, aligned to 2 MB, `madvise(MADV_HUGEPAGE)`) is 32 of them, so the
stride is the same everywhere. Slot reuse, lowest-chunk-first allocation and chunk release (patches 8 and 12) are
unchanged; a freed slot keeps the arena's free-list link in the first word of group 0. `Style` and `LayoutResults` became
pointer-sized views over a node (`node->style()`, `node->getLayout()` return them by value) that find each role in its
group by the same arithmetic; `Node::setStyle` copies values. Nodes cannot exist outside the arena: the constructors
accept only the address `allocateNode` has just returned on this thread and otherwise stop with "A yoga::Node must be
created with new" (`yoga_node_groups_tests`); `Node::reset()` rebuilds the groups in place instead of assigning a stack
temporary. A node therefore never holds a pointer to its other groups, and a copy or clone copies all seven.

### 3.2 Tests

| Test | What it pins |
|---|---|
| `yoga_node_groups_tests` | every group is exactly one aligned line (`TESSERA_CACHE_LINE_SLAB_GROUP`), `sizeof(Node) == 64`, 448 B per node; for 20 000 nodes group k is at node + k x stride, 64-aligned, in the block of its node, and no two groups share a line; group 0 aliases the node; a freed slot whose groups 1 to 6 were poisoned comes back with every group at its default; `reset()` restores every group; a stack `Node` is refused |
| `yoga_node_roles_tests` | every field of every role round-trips through the node's accessors, a clone, a reset |
| `yoga_node_arena_tests`, `layout_retained_compact_tests` | slot reuse, lowest chunk first, and the compaction of patch 12 on the new geometry |
| `yoga_clean_children_tests`, `yoga_contents_count_tests`, `layout_*`, `corpus_measure_tests` | behaviour unchanged (the randomized equivalence against a from-scratch layout included) |
| `node_ledger` | the seven groups are group rows, `yoga_node` is budgeted 64 and `yoga_node_total` 448 |

## 4. Measured

Linux box (shared, GCC 15 Release `-g -fno-omit-frame-pointer`), `guibench` pinned with `taskset -c 2`, `--bench 20`,
three alternating runs, median `main_cpu_median_ms` with the range, resident set and heap in use after the scenario in
MiB. "Before" is the parent branch (#1578, role-free node, 416 B); "after" is this branch (448 B, seven groups).

| Rows | Scenario | CPU before | CPU after | Change | Resident before | Resident after | Heap before | Heap after |
|---|---|---|---|---|---|---|---|---|
| 1000 | filter | 11.73 [11.71-11.84] | 11.82 [11.77-11.89] | +0.8% | 177.2 | 177.3 | 86.7 | 86.7 |
| 1000 | sort | 10.00 [9.96-10.01] | 10.14 [10.02-10.18] | +1.4% | 177.4 | 177.3 | 87.2 | 87.2 |
| 1000 | search | 15.45 [15.41-15.55] | 15.33 [15.33-15.34] | -0.7% | 176.2 | 176.4 | 86.0 | 86.0 |
| 1000 | scroll | 1.24 [1.21-1.26] | 1.26 [1.24-1.28] | +1.2% | 182.0 | 181.9 | 88.6 | 88.7 |
| 1000 | hover | 1.13 [1.12-1.13] | 1.12 [1.11-1.12] | -0.9% | 176.0 | 176.0 | 86.2 | 86.2 |
| 1000 | idle | 1.11 [1.11-1.12] | 1.11 [1.10-1.11] | -0.2% | 175.7 | 175.8 | 86.2 | 86.2 |
| 3000 | filter | 31.23 [31.17-31.31] | 31.04 [30.99-31.07] | -0.6% | 203.1 | 203.1 | 109.3 | 109.6 |
| 3000 | sort | 23.60 [23.54-23.66] | 23.76 [23.65-23.78] | +0.7% | 203.2 | 202.9 | 109.5 | 109.5 |
| 3000 | search | 36.19 [35.83-36.48] | 35.98 [35.71-36.22] | -0.6% | 199.1 | 199.0 | 102.1 | 102.1 |
| 3000 | scroll | 1.25 [1.25-1.25] | 1.26 [1.24-1.26] | +0.7% | 205.8 | 205.6 | 111.3 | 111.3 |
| 3000 | hover | 1.13 [1.12-1.13] | 1.14 [1.11-1.14] | +1.1% | 199.6 | 199.8 | 108.6 | 108.6 |
| 3000 | idle | 1.10 [1.09-1.10] | 1.12 [1.10-1.12] | +1.3% | 199.7 | 199.9 | 108.6 | 108.6 |

UI-thread counters (`sudo perf stat -t <ui thread>` for 5 s of the running scenario, median of three alternating runs;
misses per 1 000 instructions):

| Rows | Scenario | IPC before | IPC after | L1d before | L1d after | LLC before | LLC after | dTLB before | dTLB after | runs |
|---|---|---|---|---|---|---|---|---|---|---|
| 1000 | scroll | 1.23 | 1.22 | 14.24 | 14.32 | 1.01 | 1.00 | 0.64 | 0.65 | 3/3 |
| 1000 | filter | 1.23 | 1.23 | 16.34 | 16.41 | 1.33 | 1.31 | 0.80 | 0.80 | 3/3 |
| 1000 | sort | 1.21 | 1.21 | 17.36 | 17.36 | 1.48 | 1.48 | 0.77 | 0.76 | 3/3 |
| 1000 | search | 1.27 | 1.29 | 11.90 | 11.69 | 1.13 | 1.11 | 0.62 | 0.61 | 3/3 |
| 1000 | hover | 1.17 | 1.14 | 13.87 | 13.92 | 0.42 | 0.49 | 0.46 | 0.46 | 3/3 |
| 3000 | scroll | 1.17 | 1.17 | 16.48 | 16.80 | 1.43 | 1.28 | 1.23 | 1.27 | 3/3 |
| 3000 | filter | 1.19 | 1.20 | 16.99 | 16.98 | 1.67 | 1.63 | 1.65 | 1.67 | 3/3 |
| 3000 | sort | 1.11 | 1.12 | 20.81 | 20.86 | 2.06 | 2.03 | 2.01 | 2.01 | 3/3 |
| 3000 | search | 1.27 | 1.27 | 11.61 | 11.46 | 1.33 | 1.32 | 0.98 | 0.88 | 3/3 |
| 3000 | hover | 1.19 | 1.17 | 13.80 | 13.90 | 0.39 | 0.41 | 0.46 | 0.46 | 3/3 |

Yoga node bytes: 416 before, 448 after (+32 per node, +7.7 percent). The arena peak of a first layout (nodes live at
once, `yoga_peak`) is 2703 nodes at 1 000 rows and 6703 at 3 000, so +84 KiB and +209 KiB at the peak; at
rest the resident and heap columns above do not move beyond the run-to-run spread, and the arena still returns its
huge chunks (4 chunks, 1 huge at 1 000 rows; 5 and 2 at 3 000, identical to before).

Reading it: the split is neutral on these scenarios. CPU is within 1 percent everywhere (below the spread of the
alternating runs for most rows), IPC and the miss rates agree to the second digit, and nothing is above the +10 percent
limit. The expected win of a hot group (a clean child costs one line instead of seven) is not visible because patch 14
already makes the flex loop skip clean children and the 3 000-row scenarios spend their time in the style, paint and
retained-layout walks, not in Yoga's child scan; the expected loss (a visited child reads three or four lines of
different groups instead of straddling seven) is not visible either. The foundation is in place at a cost of 32
bytes per node. What a Yoga-bound workload (a 12 000-node benchmark that is dirty from the root) does is not measured here.

## 5. Alternatives measured or rejected

| Variant | Bytes | Verdict |
|---|---|---|
| eight 64-byte groups in one slot (hot, three style, three layout, cache) | 512 | rejected: +23 percent, mostly padding |
| roles as members of one object (slice 1) | 424 | behaviour identical by the tests, speed not measured separately; kept as the first commit, landable on its own |
| seven groups, parallel arrays by arithmetic (this change) | 448 | shipped |
| six groups (384) | 384 | not reachable: 418 bytes of data plus padding do not fit six lines without dropping measurement-cache entries |
