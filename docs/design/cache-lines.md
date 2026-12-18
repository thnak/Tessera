# CPU cache-line layout

Status: design. Companion to [`performance.md`](performance.md) section 3 (budgets) and
[`threading-and-memory.md`](threading-and-memory.md). Records findings C1-C8 of the security review
([`security-review-v1.md`](../specs/security-review-v1.md) section 12.2).

A cache line is 64 bytes on every lane this project builds for, except that Apple Silicon keeps
128-byte lines coherent (section 1). Two kinds of defect follow from that, and neither shows up in a
functional test:

- **False sharing.** Two atomics that *different threads* write, in the same line, make every write
  invalidate the other thread's copy. The counters stay correct, so no test fails and no profiler
  points at it; the cost is coherence traffic on exactly the paths the runtime is designed to keep
  cheap. The fix is to group counters by *writer*, not by meaning, and give each group its own line.
- **Straddling.** A hot struct whose size is a multiple of 64 but whose alignment is smaller starts
  at an arbitrary offset, so most instances span two lines and every sequential write touches both.

## 1. The mechanism

`include/tessera/detail/cache_line.hpp` is the one mechanism: `detail::CacheLine<T>` is `T` padded
to exactly one *sharing line* and aligned to it, so a group fills one line and the alignment never
forces a hole (which is also what keeps MSVC's C4324 quiet).

There are two constants, fixed rather than `std::hardware_destructive_interference_size`, because
the standard's value is not usable in a `static_assert` on every supported toolchain (GCC warns
that it is not an ABI constant):

- `kCacheLine` = 64 is the *layout* unit: hot structs are sized and aligned to it so they never
  straddle (`Node`, `Vertex2D`, `InputEvent`, the style records).
- `kSharingLine` is the *separation* unit for `CacheLine<T>`: 64, and 128 on Apple Silicon
  (`__APPLE__ && __aarch64__`), whose cores keep a 128-byte line coherent. The earlier text here
  said padding to 64 on a 128-byte machine "is never wrong"; that has the direction backwards,
  because two 64-byte groups side by side are one line there and false-share exactly as before.
  `-DTESSERA_SHARING_LINE_BYTES=N` overrides it, which is how the 128 layout is built and
  asserted on a lane that is not Apple.

x86-64 does not pay for 128. Measured on the Linux box (Xeon E5-2680 v4, two cores, 2 x 10^8
relaxed increments each): writers 8 bytes apart take 3,150 ms; 64, 128 and 256 bytes apart all take
about 605 ms. The Apple figure is not measured here (no Apple hardware on the box); it rests on the
128-byte line size the platform reports, and the `CacheLine<T>` size assertions cover the layout.

## 2. The groups that exist today

| Type | Groups | Why |
|---|---|---|
| `runtime::WorkerIoExecutor` | UI (`posted`, `rejected`, `peak_in_flight`, `stopping`), worker (`started`, `completed`, `failed`, `completions_dropped`), shared (`in_flight`) | The eight counters were 64 bytes declared consecutively - one line, not even aligned - so every submission and every completion invalidated the same line, and the `in_flight` CAS sat in the middle of it |
| `runtime::IoExecutor` | UI (`submitted`, `rejected`, `peak_in_flight`), worker (`completed`, `failed`, `cancelled`), shared (`in_flight`) | Same defect, seven counters |
| `ui::InputQueue` | producer (`tail`, `overflowed`), consumer (`head`) | The ring is single-producer/single-consumer; today every producer runs on the UI thread, so this is latent, but [`input.md`](input.md) section 7 anticipates a platform callback thread |
| `diagnostics::MetricsRegistry` | hot (`std::atomic<std::uint64_t>` array), cold (`SlotName` array) | Interleaved, a slot was a 32-byte name plus the 8-byte counter, so counters sat at a 48-byte stride - 1.33 per line - and every increment dragged in a name it never reads. Split, a line holds eight counters |
| `gpu::Vertex2D` | `alignas(64)` on the struct | Exactly 64 bytes but naturally 4-aligned, so three of four vertices straddled two lines and the vertex stream paid double store traffic |

## 3. Struct padding

Two hot types carried avoidable internal padding from incremental member order, and both are now
grouped by alignment:

| Type | Before | After | What was wrong |
|---|---|---|---|
| `ui::Node` | 312 | 304 | One byte after `focus_group_` and seven after `scroll_bits_`, because 1-byte members landed between 4-byte and 8-byte ones |
| `ui::InputEvent` | 344 | 320 | Seven bytes after `type` to align the `double`, three after `pointer_kind`, four of tail padding; the 256-event queue copies it on every push and pop |

Both are pinned by the `sizeof_node` and `sizeof_input_event` rows of
[`tests/golden/perf/memory_budget.json`](../../tests/golden/perf/memory_budget.json) under the
`enforce` class, so a regression fails the gate rather than showing up as a slow trend.

## 4. How it is pinned

`tests/unit/cache_line_tests.cpp` asserts every invariant above with `static_assert`s, so a
regression is a build failure rather than a slow test. The rules for new code:

- A new counter that two threads write belongs in a group, not beside the others.
- A new hot struct whose size is a multiple of 64 needs `alignas(64)`.
- A struct that grows past its budget needs a recorded decision, the same rule as
  [`performance.md`](performance.md) section 3.1.

## 5. The types that landed before the rule (issue #732)

The rule above was written after five types had already landed without it. Each has a size that is
a multiple of 64, so with the natural 8-byte alignment seven of eight instances straddle a line and
a sequential walk touches both. They now carry `alignas(64)`, and `cache_line_tests.cpp` asserts
both halves (size is a multiple, alignment is the line) for each:

| Type | sizeof | held in |
|---|---|---|
| `ui::InputEvent` | 320 (5 lines) | the 256-event ring, copied on every push and pop |
| `ui::style::Rule` | 64 | `std::vector<Rule>`, every parsed rule |
| `ui::style::MediaQuery` | 64 | `std::vector<MediaQuery>` |
| `ui::style::ThemeToken` | 64 | theme token and declaration lists |
| `ui::style::ThemePin` | 64 | the theme pin list |

`alignas` changes no offset, so the `sizeof_input_event` budget row and `kInputEventSizeBudget` are
unaffected: the cost is the tail padding a vector's allocator rounds up to, not a wider element.

**False sharing in `UiaHost`.** Its five atomics used to sit in one 64-byte line, so the UI thread's
`mark_dirty`/`tick` and the bridge thread's `flush_events` invalidated each other's copy on every
publish and every flush. They are now two `detail::CacheLine` groups, split by writer: `dirty` and
`flush_posted` for the UI thread, `root`, `raised_batches` and `failed_raises` for the bridge thread.
`cache_line_tests.cpp` asserts the host holds at least two separate groups.

`AtspiSession`'s `phase_`/`error_`/`running_` share a line, but a start/stop is a once-per-session
event rather than a per-frame one, so that is recorded as accepted rather than fixed.

## 6. `ui::Node`: locality, not sharing (god-type audit step 3)

`ui::Node` is written by one thread, so false sharing is not its problem. Its cost is locality: a
whole-scene pass (the dirty pass, the hit-test descent, the paint cull walk) reads a few fields of
every node, and those fields used to sit on four of the node's five lines. The work followed the
measurements, in this order, because the first two passes were algorithmic and the layout only
matters once they are fixed.

**Method.** `tessera_benchmark --walk [rounds]` builds the 12 000-node reference scene, runs one
full frame so it is laid out, then times three passes with `perf_event_open` counters around each:
a hot-field walk (the lower bound of any traversal), the dirty `collect + clear` over a fully dirty
tree, and `hit_test_deep` over a fixed 16 x 10 point grid. It is a report, not a gate (no budget,
never fails). It needs `kernel.perf_event_paranoid <= 1` for the counters; without that the time
columns still print and the counters read `n/a`. Numbers below are Linux Release GCC, one pinned
core, three runs within 2%; the hit checksum is identical in every row (same hits, different cost).

| Step | Hot walk ns/node (L1D miss) | Dirty ns/node (L1D miss) | Hit test us/point |
|---|---|---|---|
| Baseline | 12.7 (not counted) | 840 | 3 200 |
| `hit_test_deep` pruned + one inversion | 12.9 (3.8) | 800 (562) | 1.3 |
| Dirty clear in one post-order pass | 12.9 (3.8) | 24 (6.5) | 1.3 |
| Heap nodes on a cache line | 9.7 (3.1) | 19.5 (5.4) | 1.3 |
| First line holds the hot fields | 10.3 (2.2) | 20.8 (4.6) | 1.0-1.15 |

**Reading it.** Alignment is the large time win (about -25% on the walk). The layout change cuts L1D
misses a further 30% and speeds the hit test about 20%, but the walk and the dirty pass are within 5%
of the aligned numbers, slightly slower: the 3.8 MB tree sits in L2/LLC, so an L1D miss is cheap and
overlaps, and the node's children live in a separate vector buffer, so a visit is bounded by the
pointer chase as much as by lines. The layout is kept because it removes the misses structurally and
is pinned, not because this benchmark's wall time proves it; a larger or colder tree is where it
should pay, and is not measured here.

**What is on the first line.** `sizeof(Node)` is 304 (312 before the child list shrank, see section 10) with no padding. Offsets 0..63 as they were in
section 6 when it was written: the vptr, `parent_`, `children_`, `bounds_`, the flag word, both dirty summaries, `scroll_bits_`,
`user_select_`, `cursor_` and `focus_group_`: 8 + 8 + 24 + 16 + 2 + 1 + 1 + 1 + 1 + 1 + 1 = 64. The
36-byte transform and the z-index do not fit, so two flag bits (`kHasTransform`, `kHasZIndex`) stand
for them: the hit-test descent and the sibling walk read the bit and touch the value only when it is
set (most nodes have neither). Everything else is on demand from offset 64: the cached subtree
paint box, the transform, z-index, tab index, pseudo state, paint outsets, glass sigma, the scroll
floats, the id, and the 120-byte metadata record.

**Alignment.** Heap nodes start on a line through a class-level `operator new` (64-byte aligned
allocation), not through `alignas(64)` on the type as section 4 prescribes for other hot structs.
`Node` has many derived classes (every generated component, every test recorder); an over-aligned
base pads each of them and trips MSVC's C4324 on each. Stack and by-value nodes are not aligned,
which costs speed and never correctness. The default aligned `operator new` does not call
`operator new(std::size_t)`, so every allocation-counting test replaces the aligned forms too
(`detail/aligned_alloc.hpp`); a node allocated inside a counted region is still counted.

**How it is pinned.** `NodeLayoutCheck` in `node.cpp` asserts, on the 64-bit lanes, that each hot
field ends inside the first 64 bytes and that the first on-demand field starts exactly at 64. The
exact `sizeof(Node)` assert in `node.hpp` is unchanged in kind (now 304). A new member on line 0 by mistake, or
a reorder that pushes a hot field across the boundary, is a build failure. `scene_hit_test_prune`
pins the flag semantics (`has_z_index`, `has_transform` follow every write, including back to the
default).

## 7. Review against the CPU-architecture notes (2026-12-05)

An outside note on IPC, cache hierarchy and large objects proposed the checks below. Most were
already in place; the one real gap was the Apple line size (section 1). What exists, and what was
left out on purpose:

| Proposal | Where it already is |
|---|---|
| Split hot and cold fields | `Node`: hot fields on the first line, the rest on demand (section 6); `MetricsRegistry` hot/cold arrays (section 2) |
| Measure `sizeof`, padding, alignment per hot type | `memory_sizes_probe`; the `sizeof_*` rows of `memory_budget.json`, enforced at 0%/0% |
| Remove false sharing, 64 and 128 | `CacheLine<T>` groups by writer (section 2); `kSharingLine` (section 1) |
| Peak RSS regression against a baseline | `check_memory_budget.py` (RSS rows warn, counts and sizes enforce) and the gui-bench README tables |
| Sanitizers on large-object scenarios | the Sanitizers workflow (ASan, UBSan, TSan) |
| Per-lane suite matrix | `check_release_suites.py` |
| IPC, cache-miss and branch-miss counters | measured by hand with `perf stat` ([performance-findings.md](performance-findings.md)); **not gated** |

Not adopted: a gate on IPC or cache-miss counts. Like RSS, they move with the machine and its
governor, and a gate that fails at random gets deleted (see `check_memory_budget.py`). The counters
stay a recorded measurement. The note's per-vendor pipeline widths for unreleased cores are not
cited here because it gives no source for them.

## 8. Wide parents: read the children that matter

A table body with 3,000 rows used to cost one read of every row, several times a frame, whatever
changed: the dirty collect, the dirty clear, the summary refresh and the paint walk each looped over
all children of a dirty ancestor, at about three cache lines a node. `Node` has no spare byte for a
per-parent index (section 6), so a parent with at least `kWideChildren` (64) children keeps a side
table instead ([`wide_children.hpp`](../../include/tessera/ui/scene/wide_children.hpp)):

- **Dirty list.** The sorted positions of the children whose subtree summary may be non-Clean. It
  is a superset: `mark_dirty` and `absorb_child_dirty` add a child when its summary leaves
  Clean, the clear and refresh passes drop the ones that are Clean again, and a structural change
  (`insert_child`, `remove_child`) shifts the positions. `DirtyPass::visit`,
  `clear_subtree_dirty_below` and `refresh_subtree_dirty` read this list, so a hover that dirties
  one row visits one row.
- **Vertical index.** `subtree_paint_bounds()` records each child's vertical extent when the
  children are ordered, unrotated, unstacked and rendered. `paint_children_windowed` binary-searches
  it for the children that can reach the cull rectangle and counts the rest as culled subtrees, which
  is what the full walk reported for them. A child whose box cannot be bounded (text layout has not
  proved it fits) is *pinned*: it is visited every frame, as before, instead of making the other
  3,000 rows unculled. In the guibench `app` scenario one such row poisoned the whole table body.

The fast path is refused whenever a skipped child could differ from a culled one: a view override or
interpolated frame, the promotion policy (it observes every node), a parent with a paint payload, a
parent painted under rotation or scale, or a cull rectangle that is missing.

Measured on the Linux box, guibench `app` at 3,000 rows, hover loop, UI thread, 200 presented frames,
three runs against two on the previous `main`: instructions 2.48 G to 1.96 G (-21%), cycles 2.26 G to
2.01 G (-11%), LLC loads 15.3 M to 12.4 M (-18%), L1 data misses 75 M to 71 M. LLC *misses* moved
inside the run-to-run noise (1.3 to 2.0 M before, 1.2 to 1.8 M after), so this slice is an
instruction and LLC-traffic win, not yet a proven miss win. The remaining per-frame walks over every
row (layout application, damage tracking, style) are the next candidates.

## 9. Recorded commands are memory traffic too

`Batched2DRenderer::flush` used to record a scissor, a push-constant block and a texture bind for
every batch, although a batch exists because *one* of them differed from the batch before. A driver
that records commands into its own memory (lavapipe allocates each one and frees it when the
command pool resets) pays for all three. The profile of the 3,000-row hover frame after section 8
put the command list's acquire and reset at about a fifth of the UI thread's LLC misses.

`detail::BatchStateCache` ([`batch_state_cache.hpp`](../../src/rendering/gpu/batch_state_cache.hpp))
remembers what the previous batch of the flush set and answers "changed" per state; the flush
records only those, and `BatchSplitStats::state_skipped` counts what it did not record. The first
batch, and the first after a pipeline switch (another layout, so the pushed block and the bound sets
no longer apply), record everything. The damage-region replay is unchanged. The flush moved to
`batched2d_flush.cpp`.

Measured on the Linux box (guibench `app`, 3,000 rows, hover, guibench threads, 200 frames, three
runs against three on `main`; one `main` run was a 45% outlier and is left out): instructions
1.66 G to 1.49 G (-10%), cycles 2.79 G to 2.59 G (-7%), LLC loads 15.0 M to 12.4 M (-17%), LLC
misses 5.6 M to 4.9 M (-12%). Run-to-run spread is about the size of the cycle gain, so read the
instruction and load counts first.

## 10. Toward a 64-byte node (2026-12-05)

The owner's target: every object a frame touches is one cache line, and a node costs as few lines as
it can. `Node` is the largest (304 bytes after step 1 below, 5 lines); the work goes in steps, each
measured, because the walks (dirty, hit test, paint cull) only ever read the first line.

**Step 1 (landed): the child list is 16 bytes.** `std::vector<std::unique_ptr<Node>>` is three words
(24 bytes; 32 in MSVC Debug). `ChildList` (`child_list.hpp`) is a pointer and two 32-bit words, the same
read-only range interface, mutated only by `Node`. The 8 bytes it gave up hold the serial, the tab index
and the pseudo state, so the first line is still full and `extent_` still starts at offset 64. The size
no longer depends on the standard library, so the `NodeLayoutCheck` offsets hold in every
configuration (the width-dependent branch from issue #896 is gone).

**Step 2 (landed): the parts block.** `sizeof(Node)` is **64**, one cache line, with `parts_` last. Everything
else sits behind it in `NodeParts` (`node_parts.hpp`): one allocation of 64-byte slots, each one cache
line, aligned to it.

| Slot | Content | Bytes | Present |
|---|---|---|---|
| `Node` core | vptr 8, parent 8, child list 16, bounds 16, flags 8, `parts_` 8 | 64 | always |
| 0 `NodeIdentity` | id 8, element id 16, class 16, subtree paint box 16, serial 4, kind 2, pseudo state 1, slot mask 1 | 64 | always |
| 1 `NodeDecor` | automation id, item key, role text and parsed `AriaRole`, tab index, paint outsets, blend state | 64 | after a non-default write |
| 2 `NodePlacement` | transform 36, z-index 4 | 40 | after a non-default write |
| 3 `NodeScroll` | ten floats | 40 | scroll containers |
| 4 `NodeMetadata` | five table pointers (aria, inline style, bindings, component, paint data) and the four-byte parsed `AriaState` | 48 | when attached |

A plain node is the core plus the identity slot: **128 bytes in two allocations, not 304 in one** (a node
with a transform or a role adds one 64-byte line). The slot mask lives in the identity slot, stored in
slot order with no gaps; reading an absent slot answers from a shared default, and writing a default value
to a node without the slot (an identity transform, a zero outset, `set_scroll_offset(0, 0)`) stores
nothing: the setter runs on a scratch copy first (`Node::write_slot`). Storing a slot reallocates the
block and moves the others, so no reference into the block survives a write to the same node; the
accessors that used to return `const&` into a member (`transform()`, `paint_outsets()`) return by value.

What the passes read: the dirty pass and the hit-test descent stay on the core line. The scroll offset is
read from slot 3 only for a scroll container (a non-scrollable axis is pinned at 0 by the setter), and the
transform from slot 2 only when `hints_` says one exists. The paint cull and the dirty-mark invalidation
now read and write the cached subtree box in the identity slot, one line away from the core instead of
adjacent to it, and selector matching reads the pseudo state there too.

Measured (Linux, guibench `app`, 3,000 rows, hover, three runs each, against `main`): instructions +3.3%,
cycles +1.9%, LLC loads -2.7%, LLC misses -4% (inside the noise). The small instruction cost is the extra
indirection per read of a moved field, accepted up front. `memory_sizes_probe`: `sizeof_node` 64,
`plain_node_allocations` 2, `plain_node_bytes` 128; the first `set_aria` is 648 bytes (the 520-byte table
and the rebuilt block). `resident_bytes_per_node` in a Debug build went from 401 to 273.

**Next:** exact-fit aria, inline-style and binding tables (520, 520 and 200 bytes today), then
`PaintData` (and the other objects above one line), then a ratchet gate on per-type sizes. A node-slot slab
(adjacent identity slots for siblings) is the follow-up that would recover the locality the inline layout
had.
