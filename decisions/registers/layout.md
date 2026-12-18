# Layout decision register

One living entry point for layout decisions. [decisions/README.md](../README.md) holds the
ADR index, metadata schema and status rules; the [register index](README.md) links every
area. The generated block lists every ADR whose metadata `Area` is `layout`, grouped by status,
with supersede/amend links already resolved (do not chain-walk superseded decisions). The
block is maintained by `python3 -B scripts/gen_adr_index.py --write` and checked by the
`decisions` gate; never edit it by hand.

<!-- generated:register-decisions:start -->
### In force

- [ADR-041](../ADR-041-layout-observation.md) — Layout observation, a layout read model, and container queries second — **Implemented**.
- [ADR-079](../ADR-079-html-table-layout-engine.md) — HTML tables are a carrier-based layout engine over the grid seam — **Implemented**.
- [ADR-143](../ADR-143-layout-formatting-contexts.md) — A formatting-context layer for layout: one `LayoutContext` interface, native flex and block replacing Yoga, grid and table as contexts, grid lanes as the proof — **Accepted** (supersedes ADR-005, ADR-096).

### Superseded or withdrawn

- [ADR-005](../ADR-005-yoga-layout-adapter.md) — Yoga for Flexbox, with a small Grid subset — **Superseded** (superseded by ADR-143).
- [ADR-096](../ADR-096-yoga-maintained-fork.md) — Yoga is a maintained fork inside the repository — **Superseded** (superseded by ADR-143).
<!-- generated:register-decisions:end -->

## Open questions and recorded decisions

The entries below are the `Open questions` sections of the layout specs and design notes,
copied from the old repo-wide register. `_resolved_` marks a recorded V1 decision;
`_DEFERRED_` marks a decision that waits on the stated trigger; `_superseded_` points at a
later ADR. Answer the question in its source document first, then update its entry here in
the same change, or record an ADR and link both places.

**[`docs/design/responsive.md`](../../docs/design/responsive.md#10-open-questions)**

- **design/responsive.md#1** — `@container` stays parsed-only through V1; apps use metrics-derived size classes instead of container queries. _DEFERRED; Deferred trigger: stylesheet-v1 moves `@container` off Later; then invalidation is scoped to the container's subtree (style + layout)._
- **design/responsive.md#2** — Already decided: breakpoints are app-authored CSS; no theme breakpoint tokens; compact/medium/expanded dp ranges are guidance only. _resolved; responsive.md §2: Tessera imposes no fixed breakpoint set, so tokens would become a second source of truth._
- **design/responsive.md#3** — Already decided: backgrounds may paint edge-to-edge into the safe area; interactive content stays inside the insets unless the node opts into edge-to-edge. _resolved; responsive.md §4 states the paint/content split and the opt-in edge-to-edge rule._
- **design/responsive.md#4** — Continuity uses the existing snapshot restore: fold metrics re-arrive on restart and per-pane scroll/selection is restored; no fold-specific persistence format. _resolved; state-restoration-v1 covers fold/unfold restart (§22, §95) with per-pane scroll/selection; verified with Android in Big Step F._
- **design/responsive.md#5** — Window min/max comes from app config plus OS hints that the HAL applies; the framework adds no default minimum beyond 1x1 px. _resolved; window-resize.md §7 table assigns window min/max to app config + OS hints; HAL applies them, components never call OS APIs._

**[`docs/design/layout.md`](../../docs/design/layout.md#10-open-questions)**

- **design/layout.md#1** — V1 builds the documented Grid subset on Yoga (fixed/repeat, gap, span, basic alignment); taffy stays a candidate behind `GridEngine` only if that subset fails. _resolved; ADR-005 §4 keeps taffy as the fallback; ADR-012 static linking and the no-Rust V1 toolchain favor the subset._
- **design/layout.md#2** — Already decided: `content-box` default, both modes supported, normalized before Yoga mapping; no browser divergence is planned for V1. _resolved; doc-contradiction-resolutions-v1 #38 (owner decision) and stylesheet-v1 §11 box model._
- **design/layout.md#3** — Already decided: sticky resolves after scroll offset and before paint, clamped to its scroll container; Yoga never sees sticky. _resolved; scroll-and-gestures-v1 §6/§9 assign sticky to the scroll/layout pass, not the Flexbox engine._
- **design/layout.md#4** — `@container` is out of V1; when it lands only the container's subtree becomes style+layout dirty and ancestor boxes are reused. _DEFERRED; Deferred trigger: the release that evaluates `@container` (stylesheet-v1 §10 marks it Later); no partial implementation before then._
- **design/layout.md#5** — Line baseline comes from the tallest run's ascent (font_metrics), shared by every run; emoji/color-font fallback and per-run baseline shifts stay out of V1. _resolved; layout.md §4 metrics plus `font_metrics.hpp` ascent/descent/line-gap; text.md keeps emoji fallback out of V1 scope._
