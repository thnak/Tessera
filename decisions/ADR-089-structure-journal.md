# ADR-089: A structure journal replaces the process-wide structure epoch

- Status: Proposed
- Date: 2026-12-02
- Area: runtime
- Issues: #701, #711, #731, #732, #735, #1281
- Amends: ADR-018
- Evidence: Proposed, gated on measurement; nothing is implemented, the baseline and slices are recorded in [performance.md](../docs/design/performance.md).
- Related: issues #711, #735 (the scoped passes this builds on; closed), #731, #732, #701 (storage
  and allocation sweeps; closed), PR #1281 (`samples/guibench`, the acceptance scene),
  [dirty-rendering.md](../docs/design/dirty-rendering.md),
  [perf-735-baseline.md](../docs/design/perf-735-baseline.md),
  [performance-findings.md](../docs/design/performance-findings.md).
- Terms: the **structure epoch** is `scene_structure_epoch()`, one process-wide counter bumped
  whenever any node gains or loses a child (`include/tessera/ui/scene/structure_epoch.hpp`). A
  **structural change** is a node being inserted, removed or moved. A **whole walk** is a pass that
  visits every node of the scene. The **journal** is the per-frame record of structural changes this
  ADR proposes.
- History: **Proposed**, gated on measurement (see [Measurement gate](#measurement-gate)). Nothing here is implemented; the owner decides after the numbers are in.

## Owner decision on the gate (2026-12-23)

Windowing (building only the rows near the viewport,
[ADR-087](ADR-087-dormant-subtrees-and-windowing.md)) is **accepted** as the way the 8 ms gate is met
(issue #1285). This does not say the sample as authored passes: with `windowing="off"`, as gui-bench
asks, five probes are over at 3,000 rows (filter 41, sort 27, search 45, page switches 59, struct3
9.6 ms; with windowing on the worst is 7.7). Figures:
[baseline note](../docs/design/perf-adr-085-089-baseline.md#the-gate-re-measured-and-two-engine-costs-2026-12-23).

## Context

#735 made most frames proportional to what changed: the layout-unchanged gate, scoped style sync,
subtree paint cull, a dense style memo, a retained Yoga tree, interned property ids and styles
stored as a delta over shared defaults. Hover, scroll and a text change on a 3,000-row scene now cost
1-3 ms. A **structural change** falls outside all of it. Every one of those caches is keyed on the
structure epoch, so a single inserted node anywhere invalidates all of them at once:

| Consumer | Check that fails after any structural change |
|---|---|
| style tree | `prepare_style_tree`: `built_for_structure_epoch() != scene_structure_epoch()` then `rebuild_style_tree` (`src/app/host_style_tree.cpp`) |
| layout input | `run_layout_pass`: `reuse.structure_epoch != ...` sets `force_all` (`src/app/host_layout_gate.cpp`) |
| scoped style sync | `scoped_sync_allowed` is false (same file) |
| interaction and animation bridges | `scoped_walks` needs `whole_walk_structure_epoch_ == scene_structure_epoch()` (`src/ui/frame/frame_style_sync.cpp`) |
| layout apply | `base_valid` requires `applied_epoch == scene_structure_epoch()` (`host_layout_gate.cpp`) |
| input router | `hovered_epoch_`, `active_epoch_` (`src/ui/scene/input_router_state.cpp`) |

The counter is process-wide on purpose ("a conservative 'something changed shape' signal"), so even a
node added to another scene invalidates this one.

### What was measured

Scene: `samples/guibench` (the gui-bench dashboard port, PR #1281), `--rows N` real,
non-virtualized rows, 33,228 elements at 3,000 rows. Windows 11, MSVC, RTX 4060, release build,
`main` at `2afcd26f5`. `--bench N` posts one input and times it to the first presented frame;
`WindowHost::run()` drains in-flight GPU work on return, so the figure includes GPU completion.
Median of 15 samples, each with an untimed set-up and undo.

| Probe (what changes) | 30 rows | 300 rows | 3,000 rows | Structural? |
|---|---|---|---|---|
| hover a row | 0.7 ms | 0.7 | 1.0 | no |
| mouse wheel | 0.7 | 0.9 | 2.9 | no |
| live tick (four texts) | 0.7 | 1.4 | 2.9 | no |
| click export (opens a 3-item menu) | 2.2 | 6.9 | **88** | yes (a few nodes) |
| click compare (chart gains a series) | 2.7 | 7.7 | **83** | yes |
| click a status filter (rows hide) | 2.1 | 6.4 | **86** | yes |
| key that hides every row | 1.7 | 3.5 | **43** | yes |
| page switch to Messages | 1.9 | 10 | **126** | yes |
| page switch back to Overview | 4.0 | 18 | **206** | yes |
| click AMOUNT (sort) | 2.0 | 5.8 | **70** | reorder |

A temporary counter in `FramePipeline::sync_style` (reverted; not in the tree) showed the
**unscoped** path taken on 13 of 13 frames for the export, compare and filter probes and on 0 of 13
for hover and live tick. Opening a menu that adds three nodes costs 88 ms at 3,000 rows and 2 ms at
30: the cost follows the size of the scene, not the size of the change.

GPU is not the limit. An Nsight Systems trace with GPU metrics (100 us sampling) shows the busiest
frame of each probe at 0.4-5.8 ms of GPU time (export 1.6, compare 1.3, filter 2.5, page switches
4.1-4.4, search 5.8), against 43-206 ms on the CPU.

A flat ETW sample profile (WPR `CPU` profile, PDB build, all probes together, % of
`guibench.exe` self time; a call graph was not available) puts 85% in engine code, 12% in
`ntdll` (heap), 2% in the kernel. The top entries: `StyleDefaults::find` 4.9,
`ComputedStyle::find` 4.3, `memcmp` 3.4, `ComputedStyle::Properties::const_iterator::advance`
2.5, `DiffingStyleProvider::resolve` 2.1, `layout_digest` 1.8, three separate per-node
`sync_node` walks (style 1.7, animation bridge 1.7, paint 1.5), `SelectorIndex::match` 1.6,
`SceneStyleTree::fill_view` 1.5, `a11y::aria_hidden` 1.3, the `LayoutReadModel` sort 1.1,
`make_unique<RetainedNode>` 0.7, `isspace` 0.8 and `trim` 0.7. The profile is consistent with
several whole walks per structural frame; it does not by itself prove which caller owns which share.

### Storage and memory observations (candidates, not yet measured one by one)

These show up in the same profile or in the code read for this ADR. Each is a hypothesis to measure
before it is landed, and none is a reason by itself to change the representation.

1. **Style entries are strings.** The delta is `vector<pair<string, string>>` (a 64-byte pair on
   MSVC x64, measured; a vector of them starts at 16-byte alignment, so an entry usually spans two
   cache lines), found by name: `StyleDefaults::find(string_view)` hashes a
   name and compares bytes, `ComputedStyle::find` binary-searches names with `memcmp`. Interned
   property ids exist (#735 slice E) but the hot callers still pass `const char*` names
   (`paint_properties.cpp`: `raw(style, "opacity")`).
2. **Values are re-parsed at every use.** Paint reads a colour as text and calls `parse_color`,
   which allocates a lower-cased, trimmed copy and looks it up in an `unordered_map<string, ...>`
   of named colours (`src/ui/style/color/color.cpp`, `paint_properties.cpp`). Thousands of siblings
   share one interned style, so the same few strings are parsed thousands of times per repaint.
   This is the likely source of `isspace`, `trim` and the string-keyed `_Hash` in the profile.
3. **Several walks, one cache miss each.** The paint style sync, the animation bridge, the
   interaction sync, the a11y tree and the layout retained-box collection each walk the whole tree
   separately. A `Node` spans several cache lines; each walk pulls the lines it needs for 33,000
   nodes, so the walks pay for the same misses again.
4. **Accessibility flags are attributes.** `aria_hidden(node)` scans the node's attribute list,
   compares names and trims a value, for every node, on every a11y rebuild.
5. **Stable order assumed by dense storage.** The dense style memo (slice G) is indexed by traversal
   order, and `LayoutReadModel::publish` sorts by id when the boxes are not already in id order.
   Both assumptions break on exactly the frames this ADR targets (inserted nodes get later ids than
   their later siblings), which is why `std::sort` appears in the profile.
6. **Allocation on rebuild.** `make_unique<RetainedNode>` per node, generated list code that grows
   a `std::vector<ChartBar>` by reallocation (`_Emplace_reallocate`), and a hash plus linked list
   for the text measure cache each allocate per element when a list is rebuilt.
7. **The epoch itself is two atomic read-modify-writes per child added or removed** (`fetch_add`
   on the structure and identity epochs). At 3,000 rows this is far below the other costs; it is
   listed so it is not mistaken for a cause.

## Decision

Replace "something changed shape anywhere" by "this parent's children changed".

### 1. A structure journal

`Node::add_child`, `insert_child`, `remove_child` and the reorder operations append a record
`{parent id, child id, index, op}` to a bounded per-frame **structure journal** instead of only
incrementing a counter. Consumers hold a cursor and ask for the records since it:

```cpp
struct StructureChange { NodeId parent; NodeId child; std::uint32_t index; StructureOp op; };
class StructureJournal {
public:
    using Cursor = std::uint64_t;
    [[nodiscard]] Cursor head() const noexcept;
    // Empty span and `overflowed == true` when the cursor is older than the window or the journal
    // overflowed: the consumer then does what it does today (rebuild).
    [[nodiscard]] std::span<const StructureChange> since(Cursor cursor, bool& overflowed) const;
};
```

`scene_structure_epoch()` stays, derived from `head()`, so every consumer that is not migrated
keeps working unchanged. The journal is capacity-bounded (initial size 4,096 records, a tunable);
past the bound it records "overflow" and consumers fall back to a whole rebuild, which is today's
behaviour. A scene that replaces thousands of nodes at once (a page switch) therefore costs what it
costs today; the win is the common case of a few nodes.

### 2. Consumers patch from the journal

- **Style tree.** `SceneStyleTree::patch(journal)` removes the entries of removed subtrees, builds
  entries for inserted ones, and restyles the parent's children only when the sheet needs it.
  `CompiledStyleSheet` already answers `subtree_local()`; this ADR extends it to a small set of
  **structure sensitivities** computed at sheet compile time (none; adjacent or general sibling
  combinators; `:nth-*`, `:first/last-child`, `:empty`; `:has`). With none, only the inserted
  subtrees are styled. With a sensitivity, the affected siblings of the changed parent are restyled
  and nothing else. `:has` falls back to a whole rebuild until it is handled.
- **Stable slots instead of traversal order.** Entries live in a slab with a free list and each node
  carries a small slot index, so inserting a node does not renumber the nodes after it. This
  replaces the traversal-order assumption of the dense memo. The slot index must fit the
  `sizeof(Node)` budget (`static_assert` in `node.hpp`); if it does not, it is kept in a side
  table keyed by node id and the slab is the only storage that changes.
- **Layout input.** A changed parent becomes a root in `LayoutInputReuse::roots`, so the existing
  `keep_input` machinery rebuilds that subtree and its path instead of taking `force_all`. The
  retained Yoga tree already maps node to `YGNode`; its child list is patched for the changed
  parents.
- **Interaction and animation bridges.** The scoped walks visit the inserted subtrees explicitly and
  stop transitions and animations for removed ids from a removed-id list, replacing the
  `whole_walk_structure_epoch_` gate. Visibility keeps its own epoch.
- **Input router.** `hovered_` and `active_` are checked against the removed-id list instead of
  re-resolving on every epoch change.

### 3. Storage changes carried with it

The string-shaped items below (typed values, property ids, aria flags) are decided in
[ADR-085](ADR-085-typed-style-values.md) and [ADR-086](ADR-086-symbols-not-strings.md), which own
their design, gates and slices; they are listed here because the profile that motivates this ADR also
motivates them. The rest are decided here. Only the items the measurement gate shows to matter are
landed, each in its own slice.

- **Typed, interned style values.** Parse a colour, length or number once per distinct interned
  string and cache the result next to it, so paint and layout read `rhi::Color` or `float`
  without lower-casing, trimming or hashing. This removes the work in observation 2 and the
  allocation it implies.
- **Property reads by id.** Hot callers use a `PropertyId` constant instead of a name. The delta
  becomes `{id, value reference}` sorted by id (8-16 bytes) instead of a name string and a value
  string per entry. Custom properties keep the string path.
- **One fused walk.** The paint style sync, the interaction sync and the animation bridge visit each
  restyled node once and run in the same traversal, so a node's cache lines are loaded once.
- **Flags on the node, not in attribute lists.** `aria-hidden` (and other flags a whole pass reads)
  is a bit set when the attribute is set, kept with the existing input-policy bits.
- **Layout read model in tree order.** Boxes are looked up by slot or tree index, not by sorting and
  binary-searching ids.
- **No allocation per rebuilt element.** Reserve in the generated list code, allocate
  `RetainedNode` from a slab, and replace the text measure cache's hash plus list with a flat
  table. Measure first: this is the least certain item.

## Alternatives considered

1. **Keep the epoch and make rebuilds cheaper.** Cheaper whole walks help every frame and are worth
   doing (the storage items above), but the cost stays proportional to the scene for a change that
   is not. The measured 88 ms for a three-node menu at 3,000 rows would become perhaps 30-40 ms, not
   a few.
2. **A per-scene epoch.** Stops one scene invalidating another, which is correct but does nothing for
   the case in this ADR (one scene, one small change).
3. **Virtualize everything.** The recommended answer for long lists (`VirtualList`), and the
   gui-bench `list` scenario measures it. It does not help the scenes that are not lists (a chart,
   a menu, a page), nor a scene whose elements are real by design, as the gui-bench `app` scenario
   requires. [ADR-087](ADR-087-dormant-subtrees-and-windowing.md) proposes making that automatic for
   the idiomatic `.map`, and dormant subtrees for pages; it complements this ADR (a journal patches
   a few changes cheaply, dormancy bounds how many nodes there are to patch).
4. **Diff the whole tree against a previous snapshot.** Finds exactly what changed, but it is itself
   a whole walk.
5. **Dirty flag `Dirty::Children` on the parent only.** The node already marks `Layout | Paint |
   Render` on a parent when a child is added. It records that something changed, not what; the
   consumers above need the child and the position to patch, which is what the journal adds.

## Consequences

- A structural change costs in proportion to the nodes inserted or removed (plus siblings, for a
  sensitive sheet) rather than the scene.
- Every patch path is a second implementation of something the rebuild path already does. The risk is
  divergence, so correctness is defined as *patched equals cold rebuild* and tested that way (see
  the gate).
- `scene_structure_epoch()` remains for non-migrated code, so migration can be incremental and each
  slice is independently revertible.
- The journal is bounded and falls back to a rebuild, so a pathological burst cannot be worse than
  today by more than the cost of recording.
- Process-wide versus per-scene: the journal records node ids and each consumer ignores records whose
  parent it does not own (an O(depth) ancestor check, or a membership test). A per-root journal is
  the alternative; see the open questions.

## Cross-check on Linux

An independent profile on Linux (GCC, `perf`, 3000 rows, UI thread only, no GPU) agrees with the
Windows result. Any frame that adds or removes a node spends 75-90% of main-thread time in
`restyle_and_layout`: `fill_layout_input` 43% (including the full cascade), whole-tree `sync_style`
30%, selector-tree rebuild 7.5%, animation-bridge walk 7%, interaction walk 5%. This holds even for a
four-node menu, which confirms that the cost is the process-wide epoch and not the size of the change.

A sample-only workaround (always-present nodes toggled by a class) took menu from about 225 ms to 24 ms
and compare from 228 ms to 27 ms, so the epoch path is the whole cost for those two. Filter, sort,
search and page switch stay at 250-400 ms because they rebuild thousands of rows; that is the case
ADR-087 targets. Two findings feed this ADR: the layout-input reuse path has a 64-root limit
(`LayoutInputReuse::kMaxRoots`), so a change touching more than 64 roots falls back to a full
rebuild, and the keyed-list reconcile in the generated code was not the bottleneck.

## Measurement gate

Accept only when all of these hold on the machine that measured the table above, and repeat on Linux
GCC (every number in #735 is Linux) before the ADR is accepted.

1. **Acceptance probes.** `guibench --bench` probes at 3,000 rows, median of 15: export menu, compare
   and status filter at or below 8 ms each (from 83-88 ms); key-search at or below 8 ms (from 43);
   hover, wheel and live tick not slower than the table above. The 30- and 300-row figures do not
   regress. The page switches are expected to stay high, since they replace thousands of nodes; they
   are reported, not gated.
2. **Equivalence.** A property test applies random sequences of insert, remove and move to a scene
   with a representative stylesheet (with and without structure-sensitive selectors) and asserts that
   the patched style tree, layout boxes and painted draw list equal those of a cold rebuild, byte for
   byte. It runs under the sanitizers lane.
3. **Goldens.** The existing lavapipe goldens, including the notes sample's, are unchanged.
4. **No new allocation in the steady frame.** `frame_alloc_probe` gains a structural-toggle row
   (insert and remove three nodes in a 6,000-node scene) with its allocation count recorded before
   and after.
5. **Overflow.** A test overflows the journal and checks the fallback rebuild is taken and correct.

## Migration slices

Each slice is landed with the acceptance probes before and after.

| # | Slice | Depends on | Risk |
|---|---|---|---|
| 0 | Land the `--bench` probes in `samples/guibench` and the `frame_alloc_probe` structural-toggle row | none | low |
| 1 | `StructureJournal`, epoch derived from it, overflow path, unit tests | 0 | low |
| 2 | Structure sensitivities in `CompiledStyleSheet`; `SceneStyleTree::patch`; stable slots | 1 | high |
| 3 | Layout input roots from the journal; Yoga child-list patch | 2 | medium |
| 4 | Bridges and input router from the journal | 1 | medium |
| 5 | Fused walk; layout read model order (the string items are ADR-085 and ADR-086) | none (measure each) | medium |
| 6 | Layout read model in tree order; allocation per rebuilt element | 2 | low-medium |

Slices 5 and 6 do not depend on the journal and can be measured and landed on their own: they lower
the cost of every whole walk, which is what a page switch and a fallback rebuild still pay.

## Open questions for the owner

- **Scale.** Is a 3,000-row real (non-virtualized) scene a target, or is 300 enough? At 300 rows the
  slowest click is 8 ms and slice 2 is less urgent.
- **Budget.** Is "a few nodes changed costs a frame budget (16.7 ms at 60 Hz)" the right bar, or
  should a structural change have its own target?
- **Journal scope.** One process-wide journal with consumer-side filtering, or one per scene root?
- **`:has`.** Is a whole rebuild acceptable for sheets that use it, or must it be incremental?
- **Windows against Linux.** The numbers above are MSVC on Windows; #735 recorded Linux GCC. Which
  is the reference for the gate?

## Implementation notes

- **Slice 0** landed with [perf-adr-085-089-baseline.md](../docs/design/perf-adr-085-089-baseline.md):
  the `structural-toggle` row of `frame_alloc_probe` and the Linux baseline. The `--bench` probes
  already existed in `samples/guibench`.
- **Slice 1** landed: `include/tessera/ui/scene/structure_journal.hpp`, `src/ui/scene/structure_journal.cpp`.
  `scene_structure_epoch()` is now `head()`. Two differences from the sketch above, both because the
  journal is process-wide and a ring cannot hand out one contiguous span safely:
  - `read_since(cursor, out)` copies the records into a caller-owned vector and returns `false` for a
    cursor outside the window (the overflow case); a steady consumer reuses one vector.
  - Writers take a short mutex and `head()` is a lock-free read, instead of the epoch's two relaxed
    `fetch_add`s. The `structural-toggle` row is unchanged (allocations 14 / 86.3 / 188, about
    1.8 ms per frame before and after).

## Owner decisions (2026-12-04)

Answers to the open questions above:

- **Journal scope: one journal per scene root**, not one process-wide journal. Slice 1 landed a
  process-wide ring; it is to be reworked so a root owns its journal (see the note on cost below).
- **`:has`: must be incremental**, not a whole rebuild.
- **Reference platform for the gate: Linux GCC** (the baseline is
  [perf-adr-085-089-baseline.md](../docs/design/perf-adr-085-089-baseline.md)).
- **Scale: 3,000 rows** is a real target, so the 8 ms gate stands.

Open consequence of the first answer: a root cannot carry a 4,096-record ring on every detached
subtree that is being built (that would allocate per node of a rebuilt list). The journal is created
only for roots a consumer registered (`AppHost` registers its scene root), found from a node by
walking to its root; an unregistered root records nothing, and `scene_structure_epoch()` stays a
process-wide counter for consumers that have not migrated.

## Measurement finding (2026-12-04)

A real three-node insert and remove in the 3,000-row guibench scene (`--bench-only struct3`) costs
31.7 ms of UI-thread CPU on Linux GCC with `style_tree_rebuild=0`, `whole_walk_sync=0` and
`layout_input_force_all=0`: the style tree and layout input are already patched, not rebuilt. About
39% of the thread is layout result application and publishing (read-model sort, box collection,
`apply_node`), about 10% paint and 5% each for the accessibility rebuild and the style engine; see
[perf-adr-085-089-baseline.md](../docs/design/perf-adr-085-089-baseline.md). Consequence for the
slices: slice 2 (style patch) addresses the smallest group, so the order becomes slice 6 (layout
read model), slice 3 (layout apply from the journal), an incremental accessibility build, then
slice 2. The measurement gate's 8 ms target needs those, not the style work alone.

## Slice 6 (landed)

`LayoutReadModel` keeps boxes in tree order with a patched id index (see
[perf-adr-085-089-baseline.md](../docs/design/perf-adr-085-089-baseline.md)): `struct3` 31.7 to about
24.7 ms and `menu` 20.6 to 13.4 ms of UI-thread CPU. Slice 6's other item, allocation per rebuilt
element, is not done.

## Slice 3, result side (landed)

The measurement finding above moved the work from the layout *input* (already incremental) to the
layout *result*: `RetainedTree` splices the box list when children are inserted or removed instead of
rebuilding it, and the apply stays incremental when `structure_changes_covered` (which reads the
journal from slice 1) proves every inserted node is listed in `result.changed`.
`struct3` is 13.5 to 14.0 ms of UI-thread CPU (31.7 at the baseline), under one 60 Hz frame.
Details and the differential test: [perf-adr-085-089-baseline.md](../docs/design/perf-adr-085-089-baseline.md).
The journal is still process-wide, so another scene's inserts make the check answer false (a full
apply, never a wrong one); the per-root journal decision is not needed for this and is still open work.
Still whole-tree in the `struct3` profile: the accessibility rebuild (`a11y_modal_visits`), the paint
walk and the style syncs.

## Accessibility (landed)

The whole-tree cost the accessibility build paid on every structural change was its search for the
modal dialog, not the tree build. A process-wide count of `aria-modal` attributes lets the build skip
it while no dialog exists (`scene_aria_modal_count`). `struct3` goes from 13.5 to 8.8 ms and `menu` from
13.6 to 8.7 ms of UI-thread CPU; see [perf-adr-085-089-baseline.md](../docs/design/perf-adr-085-089-baseline.md).
No journal was needed for this one. When a dialog is open the search still walks the scene.

### Paint, read model and slot index (measured follow-up)

The remaining excess of a three-node change was found by differencing a `struct3` profile against
idle, not by reading the top of one profile: it was the read model's per-publish copy of every box, the
style tree's pointer-keyed hash table, and the accessibility build resolving the style of every
scrolled-out row. All three are constant-factor fixes, not journal work (the journal drives none of them);
`struct3` is 7.2 ms against the 8 ms gate. Details and the A/B table are in
[perf-adr-085-089-baseline.md](../docs/design/perf-adr-085-089-baseline.md). The window driver does not use
the per-node paint cache, so paint by dirty region is a separate item from this ADR.
