# ADR-096: Yoga is a maintained fork inside the repository

- Status: Superseded
- Date: 2026-12-07
- Area: layout
- Issues: none
- Superseded-by: ADR-143
- Evidence: Superseded by [ADR-143](ADR-143-layout-formatting-contexts.md); the fork bookkeeping exists in [UPSTREAM.md](../third_party/yoga/UPSTREAM.md) and [PATCHES.md](../third_party/yoga/PATCHES.md) until slice 8 removes Yoga.
- Related: [ADR-005](ADR-005-yoga-layout-adapter.md) (Yoga layout adapter), [ADR-095](ADR-095-park-removed-list-rows.md),
  [ADR-087](ADR-087-dormant-subtrees-and-windowing.md), [dependencies.md](../docs/specs/dependencies.md),
  [`third_party/yoga/UPSTREAM.md`](../third_party/yoga/UPSTREAM.md),
  [`third_party/yoga/PATCHES.md`](../third_party/yoga/PATCHES.md), [native GPU comparison](../docs/design/perf-native-gpu/README.md)
- History: **Proposed** (the owner asked for this on 2026-12-07; the directory move in section 5 is not decided here)

## Context

Yoga `v3.2.2` (`8e31207cf5d5e6bd9ec06b55a5a5b2d492dde2d9`) was imported on 2026-11-08 as a vendored dependency.
Since 2026-11-25 eight commits changed it. Against upstream, **15 files differ (13 modified, 2 added), about +563
and -46 lines**, in eleven patches: caches, the node's size and allocation, an O(1) child-list splice, a dirty-owner
mark that lets the box walk skip clean subtrees, an iterator that no longer allocates. Each was measured and each
exists because the stock engine's cost followed the number of nodes, not the size of a change.

The current profile points at more of the same. In the 2026-12-07 profile of the slow steps at 3000 rows
([native GPU comparison](../docs/design/perf-native-gpu/README.md), section 7) sorting the orders does no style work,
and layout is 83 % of the main thread, with Yoga's `calculateLayout` recomputing the flex basis of every row. Fixing
that is a change inside Yoga's cache and dirty rules, not in the adapter.

What was missing is the bookkeeping that a fork needs:

- The ten patches were described in one table cell of `dependencies.md`, which said "ten"; there are eleven.
- Nothing named the upstream commit, so "what did we change" meant diffing against a clone of a tag found by hand.
- `THIRD_PARTY_NOTICES.md` said "Yoga, MIT, Meta Platforms" and nothing about modification, although the code a
  user ships is modified.
- The directory is treated as third party (formatting excluded, warnings off) and the policy for taking upstream
  fixes was unwritten.

## Decision

1. **Yoga is a maintained fork.** The code in `third_party/yoga` is ours to change for engine performance and
   behaviour that the UI needs. There is no scheduled rebase on upstream. An upstream fix or release is taken when
   we choose to, and every such merge is logged (sync log in PATCHES.md).
2. **Identity is recorded in the directory.** [UPSTREAM.md](../third_party/yoga/UPSTREAM.md) names the project, the
   repository, the base tag and commit, the license, the copyright holder as written in `LICENSE` ("Facebook, Inc.
   and its affiliates") and in the file headers ("Meta Platforms, Inc. and affiliates"), what was imported and what
   was left out. [PATCHES.md](../third_party/yoga/PATCHES.md) lists every patch with its files, commit and
   measured reason. `dependencies.md` and `THIRD_PARTY_NOTICES.md` link to them and do not repeat the list.
3. **The license is kept exactly.** MIT asks for the copyright and permission notice to stay with copies and
   substantial portions. `third_party/yoga/LICENSE` stays byte-identical to upstream's, upstream's file headers are
   never edited, and the notice of the binary distribution keeps the attribution, now marked "modified". Our own
   changes and new files are under the repository's MIT license, which is compatible. Nothing in the project
   implies endorsement by Meta.
4. **Every change is marked.** A change to an upstream file gets a comment that starts with `Tessera patch` (or
   `Local patch`) and a row in PATCHES.md in the same commit. The directory stays excluded from the formatter so
   a diff against upstream stays readable.
5. **The directory does not move in this ADR.** Moving it to `src/ui/layout/yoga/` would make it first-party in
   the tree. It changes nothing in the license duty and little in the build (nine references to the path, the
   `tessera_yoga` CMake target, `scripts/format.sh`); it would be a `git mv` that keeps blame. It stays a
   follow-up, to be decided with its trade-off: the formatter and warning exclusions would have to stay, so the
   first-party label would not change how the code is checked.

## Consequences

- A reader can answer "what is different from Yoga, and why" from two files, and a license audit finds the origin,
  the holder and the modification in one place.
- Patches to the engine do not need a justification for touching "a dependency". They need a PATCHES.md row, a
  marker comment and a test.
- Upstream bug fixes are not free any more. A merge costs a three-way diff over 15 files, and the sync log is the
  record that it was done.
- The count in the old table cell is corrected from ten to eleven.
- A cheap check is possible and not built: a script that fails when a file under `third_party/yoga/yoga`
  contains `Tessera patch` or `Local patch` and is not named in PATCHES.md. Add it when the first patch is
  forgotten.

## Alternatives considered

- **Keep it a plain vendored dependency.** Rejected: it is already eleven patches and +563 lines away from upstream,
  and the label hides that from anyone auditing licenses or reading the build.
- **A GitHub fork (`thnak/yoga`) fetched at configure time.** Rejected: it needs the network at configure time,
  breaks a one-tree build and offline CI, and the repository rule is static linking of pinned sources
  ([dependencies.md](../docs/specs/dependencies.md)). The fork's history would be nice to have; `git log --
  third_party/yoga` and PATCHES.md give the part that is used.
- **Rebase on every upstream release.** Rejected as a policy: three of the patches change layout-result and node
  layout, which upstream edits often. Taking upstream by choice, with a log, keeps the cost visible.
- **Rename the `facebook::yoga` namespace and the `YG*` C API.** Rejected for now: it would make every merge
  from upstream harder for no benefit, and the adapter already hides Yoga types from the UI
  ([dependencies.md](../docs/specs/dependencies.md), section on `ui::LayoutEngine`).

## Patch 14: a dirty parent keeps its pass when its dirty children are size-stable

The flex pass of a container visits every child, and a container is dirty whenever one child below it is. A
table body of 3 000 cached rows therefore re-ran its measure and layout passes over all of them when three rows woke
or parked ([node-footprint](../docs/design/node-footprint.md), section 6; `perf-scale-with-rows.md`, section 5).
The patch skips the pass when its result cannot change. Rules, all checked in `algorithm/CleanChildren.cpp`:

1. **Why a node is dirty is recorded**: `styleChanged` (its own style, config or a forced mark) and
   `childListChanged`. A node dirty only because a descendant is has both clear. A laid-out node clears both.
2. **A child is size-stable** when it has no measure function, its own style is unchanged, it is a non-absolute
   `display: flex` item with no absolute descendant, and every call since its style last changed asked for an
   exact size in both axes (`sawInexactCall` is false). A StretchFit node's measured size is its available size
   bounded by its style, whatever its children, so its content cannot change what the owner computes from it.
   The record is kept across cache resets and starts over only with a new style, because a skipped pass leaves
   calls unseen by the cache that is about to be dropped.
3. **The parent keeps its pass** when it is a no-wrap column (no baseline alignment) with no percentage length
   (the owner's size is not part of the cache key), unchanged style and child list, and
   is called again with the arguments of its last pass of the same kind (so the cached result applies and the
   constraints it gives each child are the same). Every dirty child must be size-stable; more than 1 024, or one that
   is not, runs the full pass. Nothing is touched before that is decided. A dirty display:contents child (a component
   wrapper) is looked through: its own style and child list must be unchanged, its dirty children are the parent's
   layout children, and a layout pass resets it as the full pass would (empty layout, new-layout mark, clean).
4. **A layout pass lays out the dirty children again** under their last constraints, with the owner sizes of
   step 2 of `calculateLayoutImpl`, and visits no other child. A measure pass that keeps its result does not mark
   the parent visited in this generation, so the layout call of the same frame still lays out the dirty rows. For
   the same reason a measure pass that runs in full no longer clears the dirty flag of the display:contents nodes
   under the parent (only the layout pass does): cleared early, they would hide a dirty child from the next scan
   and stop the propagation of a later change.

Cost: one scan of the child list reading each child's dirty bit per kept pass, instead of the seven cache lines a
child per pass of the full algorithm; clean rows no longer raise `hasNewLayout`, so the box walk skips them too.
Not covered, by choice: a row whose size comes from its content (auto height), wrap, a row-direction parent, a
parent with percentages. They run the full pass as before. Design questions answered here for the owner: the
record is per node and never relaxed (an auto-height row that later gets a fixed height stays unstable until its
node is re-created); the dirty children are listed on a per-thread stack that grows once, not allocated per pass,
and the limit is 1 024 entries.

## Patch 17: the keep extended to row direction

Patch 14 excluded row-direction parents by construction (`isColumn` in `canKeepCleanChildren`); a row container
therefore re-ran the whole flex pass when one fixed-size item was dirtied, while the equivalent column kept. At
2 000 fixed-size items that was 2 000 item visits and an 848 us median against the column's 1 visit and 10 us
(`tests/benchmarks/cpu/row_skip_probe.cpp`). The extension keeps the same size-stability proof and bit-identical
requirement, and adds exactly the terms that make a row different from a column:

1. **Baseline alignment** is the only row-only positioning term: a row owner places a baseline-aligned child by
   its baseline (steps 6 and 8 of `calculateLayoutImpl`), and `calculateBaseline` reads through the child's
   subtree. A column never baselines a child (`isBaselineLayout` is false for columns and
   `resolveChildAlignment` maps `Baseline` to `FlexStart`), so the check is inert there. For a row owner the
   keep additionally requires `isBaselineLayout(parent)` false (neither `align-items` nor any child's
   `align-self` is `Baseline`) and no node under a dirty child carrying a baseline (no baseline function, no
   reference-baseline node). The subtree walk matches the existing absolute-descendant walk.
2. **Space-distribution `justify-content`** (`SpaceBetween`/`SpaceAround`/`SpaceEvenly`) is excluded for rows:
   its offsets are recomputed from the line total, which the keep does not re-derive.
3. **Wrap stays excluded in both directions.** `align-content` and the line-break pass rewrite positions even
   when every item size is stable, so the same guard does not generalize to wrap rows.

The fuzz also found an upstream staleness hole the keep depends on: `YGNodeSetBaselineFunc` stored the callback
without dirtying, so a baseline-function change on an attached node left cached boxes wrong by construction
(a 2.4 pt drift in the fuzz, reproduced with the keep disabled). The setter now marks dirty and propagates on a
presence change, as `YGNodeSetIsReferenceBaseline` already did upstream; setting the same function is a no-op.
After the extension the probe reads 1 visited item and a 26 us median for the row, boxes bit-identical to a
from-scratch layout (60 seeds x 120 randomized edit steps, exact float equality).

## Patch 16: the node as role types and seven cache-line groups

The owner rule is that every per-node record is split into pieces of at most 64 bytes. `facebook::yoga::Node` was 416
bytes in one object. The patch does it in two steps. **Roles**: sixteen named types (tree links, dirty state, layout
result, layout box, flex state, three measurement-cache roles, callbacks, context, resolved size, four style roles), one
responsibility each, reached through accessors; `Style` and `LayoutResults` keep their method names. **Placement**: the
roles are packed into seven aligned 64-byte groups, group 0 at the node address (`YGNodeRef` stays its identity) and
the others at `node + k * 9 344` inside the same 64 KB block of the arena, so there is no table and no lookup, and the
cost is 448 bytes per node instead of 416 (a naive eight-line split would be 512). Consequences: a Node cannot live
outside the arena (constructors check, `reset()` works in place), `Style` and `LayoutResults` are views that must not
outlive their node, and arena blocks are 64 KB (146 nodes) instead of 64 KB of 416-byte slots. Measured neutral (CPU within
1 percent, counters equal); numbers and the rejected variants are in
[yoga-node-roles.md](../docs/design/yoga-node-roles.md). Row 16 of [PATCHES.md](../third_party/yoga/PATCHES.md).
