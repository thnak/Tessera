# Per-node records in cache-line groups: the rule, the gate, what is split and what is not

Status: gate and retained-node groups landed, 2026-12-10 (`perf-cacheline-split`, based on main after #1573 and #1577).
Owner decision on #1573: every per-node object larger than 64 bytes is split so each piece is at most one cache line
and line-aligned where it lives in an array or a slab. A temporary regression in speed and memory is accepted; the point
is a clean layout to optimize from. This note is the inventory behind that rule. The byte ledger it extends is
[node-footprint.md](node-footprint.md); the older locality note is [cache-lines.md](cache-lines.md).

## 1. The rule

1. A record a scene node owns is a set of **groups**. A group is one named type of at most 64 bytes (`sizeof`), chosen
   by access pattern: the fields a whole-scene pass reads at every node together, the fields only a rebuild writes
   together, the rarely set fields together, one group per subsystem (layout, style, paint, input, a11y, animation).
2. A group that lives in an array or a slab (a pool slot, a block of slots) is also **aligned** to 64, so it is exactly
   one line and two neighbours never share one. A group that is allocated on its own (the target of a pointer) only has to
   fit.
3. Groups refer to each other by an address inside the same slot (the retained node core and its groups), by a 32-bit
   index into a table (style-tree slot numbers, accessibility indexes) or by one owning pointer that stays null until
   the first non-default write (`NodeParts`, `PaintData`). No group embeds another group's fields to save an indirection.
4. No allocation on the frame path for any of it; a group that is created on first write says so where it is declared.

## 2. The gate

| Where | What |
|---|---|
| `include/tessera/detail/cache_line.hpp` | `kRecordCeiling` (64), `TESSERA_CACHE_LINE_GROUP(T)` (fits one line) and `TESSERA_CACHE_LINE_SLAB_GROUP(T)` (exactly one aligned line); a compile error names the type |
| the type's own header | the macro, next to the definition, so a growth fails the build of whatever includes it |
| `tests/benchmarks/memory/node_ledger_probe.cpp` (CTest `node_ledger`) | `group` rows: the line is the ceiling, whatever the history. `over_line` rows: a record that is still above a line, with the size it has now as its ceiling (it cannot grow while it waits); the probe also fails when an `over_line` record reaches 64, so the row is turned into a `group` row instead of lingering |
| `tests/unit/retained_groups_tests.cpp` | layout facts, a round trip through every group, slot reuse resetting every group, a randomized differential against the from-scratch layout |

The existing `memory_budget.json` rows (`sizeof_node`, `sizeof_paint_data`, ...) are unchanged: nothing in this change moves
a byte of them, so no budget was raised. The ceilings are in the probe rather than in the JSON because the JSON ratchet
is a two-sided pin of ABI constants measured by `memory_sizes_probe`, while this gate is one-sided (at most 64) over
types that live in the layout engine's private headers, which that probe does not link.

## 3. Groups that are already one line

Measured by `node_ledger_probe` (GCC 15, Release, x86-64). Every row is asserted at its definition.

| Owner | Group | Bytes | Aligned | Holds |
|---|---|---|---|---|
| `ui::Node` | `Node` | 64 | heap (`operator new`) | vptr, parent, child list, bounds, hints, dirty, input and scroll-style bits, the `parts_` pointer |
| `NodeParts` slots | `NodeIdentity` | 40 | slot of 64 | id, names, subtree box, serial, kind, pseudo state, slot mask |
| | `NodeDecor` | 64 | slot | role, automation id, item key, tab index, paint outsets |
| | `NodePlacement` | 40 | slot | transform, z-index |
| | `NodeScroll` | 60 | slot | offset, content size, scrollport insets, animation target |
| | `NodeMetadata` | 40 | slot | pointers to the lazy tables (aria, inline style, bindings, component, paint data) |
| | `NodeScrollFx` | 64 | slot | scrollbar look and the state of a moving scroller |
| `PaintData` | `PaintData` | 56 | in the metadata table | kind, wrap, align, max lines, text, two lazy pointers |
| | `PaintDataTextBlock` | 64 | yes | text style override, inline spans (lazy) |
| Retained layout | `RetainedNode` | 64 | pool slot | Yoga node, id, children, parent, box range, `aux` |
| | `RetainedWalk` | 64 | yes | per-pass marks and the style-derived facts |
| | `RetainedBox` | 64 | yes | the box last read off Yoga, the text-fit fact |
| | `RetainedText` | 64 | yes | text a measure callback reads, padding |
| | `RetainedStyle` | 64 | yes | the resolved text style |
| | `RetainedLists` | 64 | yes | reconcile scratch, grid subtree input |
| Style tree | `StyleNode` | 64 | in a stable-vector chunk | the selector view |
| | `StyleLinks` | 48 | lazy | child list of a non-leaf |
| | `ComputedStyle` | 16 (+1 flag) | memo array | shared storage handle |
| Read model | `LayoutBox` | 48 | array | one box per node |
| a11y | `A11yNode` | 64 | array | the node; text and child links are in a lazy block |

`RetainedAux` (320) is not a record of its own: it is exactly the five retained groups in a fixed order
(`layout_retained_groups.hpp`, offsets 0, 64, 128, 192, 256 asserted), and it sits right behind the 64-byte core in one
pool slot, so a retained node is six consecutive lines and a slot starts on one (`alignof(Slot) == 64`). That is the split
the owner asked for: a pass that reads the walk group touches the core's line and the next, never the text style or the
reconcile scratch. What it does not do is put the walk groups of consecutive nodes next to each other (a struct of
arrays); see section 5, decision 2.

## 4. Records that are still above a line, and why

Each is an `over_line` row with its ceiling (lower it when a record shrinks; never raise it).

| Record | Bytes | Per node | Proposed groups (each at most 64) | Why not in this change |
|---|---|---|---|---|
| `facebook::yoga::Node` | 416 | one per laid-out node | see section 4.1 | upstream value classes (`Style` 144, `LayoutResults` 168) whose private members are touched throughout `Style.h` and `LayoutResults.h`; a patch that is not small, in files #1576 also edits (`node/Node.h`) |
| `RetainedAux` | 320 | one per laid-out node | already its five groups | an aggregate by design, see section 3 |
| `PaintDataRareBlock` | 256 | nodes with a vector, image, decoration or gradient | vector (`PaintVectorStyle`), image, decoration, gradient, one allocation each | a node with only a gradient allocates 256 B for the block plus the 192 B gradient; four lazy pointers do not fit the 56-byte `PaintData` without growing it, so the split needs a decision (below) |
| `PaintImageStyle` | 72 | image nodes | 64 by moving `load_observer` and `sources` (16 B) to a second group | needs the pair at every `image()` call site |
| `TextDecoration` | 128 | the focused text input | caret and selection (about 48), IME preedit (about 56), placeholder (32) | boxed and set only while editing; no frame-path cost |
| `LinearGradient` | 192 | gradient backgrounds | stops (8 x 20 = 160) cannot be one group: stops in two lines, shape and angle in a third | the stop table is data, not a record |
| `PaintCacheSignature` | 272 | one per cached paint record (bounded by `max_entries`, 256) | node and box, scroll state, sink mapping, context bits, glass limits | an equality key; comparing the groups in order would also early-out, a behaviour change to measure |
| `SubtreeRecord` | 176 | one per cached subtree (bounded, 512) | op list, gradient list, stats delta | bounded cache, not per node |
| `SlotTable` | 232 | one per scene | already one array per concern | a container of vectors, the per-slot cost is in its arrays |
| `AriaTable`, `InlineStyleTable` | 520 each | nodes that set aria or an inline style | fixed arrays of entries: split by entry kind | lazy, private nested types |
| a11y `Payload` | 544 | nodes with a name, value or description | positions (about 32), three 128-byte text buffers (two lines each), the child array | bounded text buffers are data, not records; they cannot be one line each |

### 4.1 The Yoga node, as a proposal (patch 16)

`Node` is 416 B: flags and callbacks (40), `Style` (144), `LayoutResults` (168), owner, children vector, config,
processed dimensions, contents count (64). It spans seven lines and its slot is not line-aligned (416 is 6.5 lines), so
every node straddles a boundary; patch 14 already made the flex loop skip clean children, which is the main reader.
A split into at most 64-byte groups, all in members that are already private:

| Group | Fields | Bytes |
|---|---|---|
| header and links | flag bits, line index, context, three callbacks, owner, config, contents count | 64 |
| children | the child vector and processed dimensions | 40 |
| style, flow | direction, flex-direction, justify, align x3, position type, wrap, overflow, display, box sizing (bit fields), flex, grow, shrink, basis, aspect ratio, gap, dimensions | about 48 |
| style, box | margin, padding, border (3 x 18) | 54 |
| style, position and pool | position (18), value pool | about 58 |
| layout, result | dimensions, measured dimensions, position, flags, direction, line count | about 48 |
| layout, insets | margin, border, padding (3 x 16) | 48 |
| layout, cache | two inline measurements, generation, the lazy block pointer | 64 |

That is eight aligned lines, 512 B per node against 416, a 23 percent growth of the largest per-node record at the peak
and in the arena, in exchange for a node that a flex loop reads in two or three lines instead of seven. It is not in
this change because it moves every member access in `Style.h` and `LayoutResults.h`, and because the growth is the
largest single regression the owner would be accepting; decision 1 below asks.

## 5. Open decisions

1. **Yoga node split (section 4.1).** Do it as patch 16, 416 to 512 B? Or keep 416 and only align the arena slot
   (448 B, +32, no group is smaller)? Or leave Yoga alone and attack the peak with born-parked rows (#1576)?
2. **Retained groups as separate slabs.** Moving `RetainedWalk` into its own chunked array (a 32-bit index in the core
   replacing the `aux` pointer) would make a walk over many nodes read dense lines. It costs a chunk lookup in every Yoga
   callback (the callback gets only the core) and the groups would be freed separately; the current layout keeps both
   lines adjacent and adds nothing to a callback.
3. **`PaintDataRareBlock`**: four lazy blocks need either a 16-byte growth of `PaintData` (56 to 72, over its pinned
   `paint_slot_bytes` budget) or one more indirection through a directory block.

## 6. Measured effect

This change moves no byte of any record that is already a group and only makes the retained slot's layout checkable, so
the expected effect is none; it is measured to say so. Linux box, GCC 15 Release `-g -fno-omit-frame-pointer`,
`guibench` pinned with `taskset -c 2`, `--bench 20`, three alternating runs, median `main_cpu_median_ms` (range in
brackets), resident set and heap in use at rest in MiB. "Before" is `origin/main` (84090429); "after" is this branch.

| Rows | Scenario | CPU before | CPU after | Resident before | Resident after | Heap before | Heap after |
|---|---|---|---|---|---|---|---|
| 1000 | filter | 12.88 [12.77-12.90] | 12.78 [12.73-12.91] | 180.12 | 180.18 | 100.35 | 100.35 |
| 1000 | sort | 10.63 [10.54-10.64] | 10.57 [10.51-10.59] | 180.04 | 180.08 | 100.35 | 100.35 |
| 1000 | search | 15.71 [15.63-15.87] | 15.73 [15.66-16.98] | 180.05 | 179.97 | 100.35 | 100.35 |
| 1000 | scroll | 1.41 [1.39-1.57] | 1.49 [1.49-1.53] | 179.95 | 179.98 | 100.35 | 100.35 |
| 1000 | hover | 1.29 [1.29-1.32] | 1.25 [1.25-1.31] | 179.90 | 180.06 | 100.35 | 100.35 |
| 1000 | idle | 1.29 [1.28-1.39] | 1.31 [1.25-1.32] | 179.94 | 180.04 | 100.35 | 100.35 |
| 3000 | filter | 35.78 [35.64-35.89] | 35.78 [35.72-35.86] | 240.92 | 240.97 | 147.38 | 147.38 |
| 3000 | sort | 25.95 [25.86-26.15] | 26.01 [24.83-26.08] | 240.85 | 240.83 | 147.38 | 147.38 |
| 3000 | search | 36.94 [36.60-37.21] | 36.75 [36.71-36.93] | 241.02 | 240.93 | 147.38 | 147.38 |
| 3000 | scroll | 1.27 [1.26-1.28] | 1.29 [1.28-1.29] | 240.77 | 240.96 | 147.38 | 147.38 |
| 3000 | hover | 1.15 [1.11-1.16] | 1.16 [1.14-1.18] | 240.90 | 240.83 | 147.38 | 147.37 |
| 3000 | idle | 1.14 [1.14-1.19] | 1.17 [1.14-1.18] | 240.95 | 240.95 | 147.38 | 147.38 |


Counters of the UI thread (`perf stat -t`: IPC, L1d, LLC, dTLB) were not taken: `perf` needs `sudo` on the shared box and
the agent has none. The static layout is identical on both sides (`retained_slot` 384, `yoga_node` 416, `node` 64), so
no counter would move; the owner's table for the first split that does change a size (decision 1) should carry them.
