# ADR-125: Rows that start outside the window are born parked

- Status: Implemented
- Date: 2026-12-09
- Area: runtime
- Issues: none
- Amends: ADR-087
- Evidence: [dormancy_shape.cpp](../src/ui/frame/dormancy_shape.cpp) and [born-parked-rows.md](../docs/design/born-parked-rows.md) implement born-parked rows; owner review of the two choices is pending.
- Related: [ADR-095](ADR-095-park-removed-list-rows.md), [ADR-121](ADR-121-lazy-is-lazy-init.md),
  [ADR-123](ADR-123-interaction-cost-independent-of-off-screen-rows.md), [ADR-096](ADR-096-yoga-maintained-fork.md),
  [born-parked-rows.md](../docs/design/born-parked-rows.md), [node-footprint.md](../docs/design/node-footprint.md) section 6 item 1
- History: **Implemented**, owner review of the two choices in [Open for the owner](#open-for-the-owner) pending

## Context

ADR-087 parks the children of a `content-visibility: auto` node whose box is outside its scrollport. The decision reads a
committed box, so the first frame of a scene (no boxes yet) styled, laid out and retained every node, and the dormancy pass
freed the far rows afterwards. On the 3 000-row guibench scene the first layout built a Yoga node and a retained node for all
48 391 nodes (peak 48 904 Yoga nodes, 241 MiB resident) and kept 6 703. Compaction (node-footprint.md) returns the arena, not
the peak.

## Decision

1. **A scene is parked before it is styled.** The dormancy pass is bound to the stylesheet before the first restyle. When the
   selector tree is rebuilt (first frame, stylesheet or theme change, a sheet whose selectors read siblings or descendants),
   `Dormancy::park_unplaced` runs over the fresh capture, through its memo, and parks every `auto` or `hidden` node that was
   never laid out. The tree is captured again without what they hide, so the style tree, the layout input, the retained
   layout and the read model never see those nodes. The existing window loop wakes the shells inside the window after the
   first layout, in the same frame. A node that was laid out is never parked here: the incremental path and the post-layout
   pass decide those.
2. **A shell that was never measured gets a size from rules, not from zero.** Measured height, then
   `contain-intrinsic-size`, then its own fixed px `height`, then the height last measured for a row of the same style,
   then the 32 px estimate of virtualization-v1. `hidden` takes zero (size containment). A zero shell made every row
   fit in the window and wake together, which is the peak this removes.
3. **A wake keeps the viewport still.** After the layout that follows a wake, the scroller's offset moves by the sum of the
   (measured less placeholder) heights of the rows that woke at or above the offset. State only, no Scroll event, no damage
   beyond paint. A row that woke inside or below the viewport changes nothing; one that straddles the top is not anchored.
4. **`scroll_into_view` of a node below a parked node reveals the parked node's box**, the placeholder, so the scroll lands
   in the window and the pass wakes the row; a placeholder that comes from below is aligned at the start edge, because the
   row grows when it wakes. No new API; `scrollIntoView` from a handler, focus requests and the harness
   share the function.
5. **Semantics are ADR-087's.** Accessibility of parked content is omitted until woken; find-in-page and automation by key see
   realized nodes (a windowed list answers by key); a parked node is not focusable until woken; `windowing="off"` lists and
   stylesheets without `content-visibility` are unchanged byte for byte (goldens).

## Consequences

- The first layout builds the shells and the rows near the viewport: at 3 000 rows the Yoga peak falls from 48 904 to 6 703
  and the resident set at rest from 241 to 183 MiB (measured in [born-parked-rows.md](../docs/design/born-parked-rows.md)).
- The first frame wakes rows in up to four rounds of the existing loop (a wake changes sizes, which brings more rows into the
  window). A scene that needs more asks for another frame, as the loop already does.
- A row that never wakes never costs a style slot, a Yoga node, a retained node or a paint record. Its scene `Node` still exists:
  not building those is the compiler-side third level of ADR-087 section 4.
- The pass's walk through a wide parent's vertical index subtracted the parent's scroll offset twice when the parent is
  itself the scroller; fixed here, because a born-parked list directly in a `Scroll` is the first to need it.
- A wrong estimate is corrected on wake with the anchor, so a row above the viewport never moves what is in view; a row below
  moves only what is after it.

## Alternatives considered

- **Park after the first layout only (before).** Costs the peak.
- **Reconcile the first tree instead of capturing it twice.** Leaves 45 000 retired slots allocated until the next rebuild
  and trips `needs_rebuild`; a second capture is cheaper than carrying them.
- **Zero-height shells.** Every row fits in the window, so every row wakes in the first frame.
- **Anchoring the scroll in codegen for windowed lists only.** Windowed lists have it (ADR-087 4c); this is the
  `content-visibility` path, which the host owns.

## Open for the owner

- **Estimate.** 32 px for an `auto` row with no intrinsic size, no fixed height and no sibling measured, from
  virtualization-v1. An author who wants less error writes `contain-intrinsic-size`.
- **`hidden` rows born parked have zero height** unless they declare `contain-intrinsic-size` (CSS size containment). Before,
  a `hidden` row kept the height it measured at the first layout; no guibench or gallery page has one.
