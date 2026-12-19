# ADR-121: `lazy` is lazy initialization, never code loading

- Status: Accepted
- Date: 2026-12-09
- Area: compiler
- Issues: #1563
- Evidence: Accepted (decisions 1-3 and the slot-host part of decision 5 implemented, decisions 4 and 6-9 open): [emit_lazy_branches.cpp](../src/compiler/codegen/src/children/emit_lazy_branches.cpp) and [codegen_lazy_tests.cpp](../tests/unit/codegen_lazy_tests.cpp) implement lazy initialization.
- Related: [ADR-118](ADR-118-persisted-state-use-storage.md) (`useIntersection`), [ADR-067](ADR-067-pending-ui-transitions-suspense-lazy.md) item 6, [ADR-087](ADR-087-dormant-subtrees-and-windowing.md)
  slice 6, [ADR-080](ADR-080-conditional-instance-keeps-state.md), [ADR-120](ADR-120-build-time-names-and-style-tables.md),
  [pending UI spec](../docs/specs/pending-ui-v1.md) section 7, [router shim spec](../docs/specs/router-shim-v1.md),
  [compiler node state](../docs/design/compiler-node-state.md) section 2.1
- History: **Accepted** (owner, 2026-12-09; issue #1563). Decisions 1 and 2 are implemented (the `lazy` mark on the IR node and `TESSERA_LAZY_INELIGIBLE` on every ineligible conditional shape, bare element branches included since #1563's diagnostic slice); the route-level spelling of decision 3 (`mount="idle"` on the route element) is tested; decision 5's slot-host case is now built late for eligible slot-content branches outside a list item (a lazy leaf route written in a layout's slot content builds on first show and at idle), while the layout itself stays eager and list-item slot content stays ineligible with its reason; the docs describing `lazy` say lazy init, never code loading. Decision 4 (per-route static data) remains open: ADR-120 tables still install at start-up, there is no route-to-table mapping, and ADR-120 slice 2 is not built. Decisions 6 to 9 (lazy images and measurement) remain open.

## Context

`const Heavy = lazy(() => import("./Heavy"))` is accepted as a compile-time import (ADR-067 item 6): the front end reads it as
`import { Heavy } from "./Heavy"`. A native Tessera app is one binary and fetches no
code, so nothing is split or loaded late, and nothing will be. What a React author means by `lazy` is "do not pay for
this screen until it is needed", and the part of that which a single binary can honor is **initialization**: building
the subtree, its state, effects and per-route data on first show.

Router routes already lower to `tesseraRoutePattern === "/p" && <X />`, and ADR-087 slice 6 builds a conditional
component instance on its first show by default. The instances that are not eligible (an `{children}` slot such as a
layout route with `Outlet`, behaviors, a form role, a context read, size observation, a bare element branch) are built
eagerly and silently. An author who wrote `lazy` believes the route is deferred while startup still pays for it.

## Decision

1. **`lazy` is lazy init.** No lazy binary loading, no code splitting, no plug-in download in Tessera. Every document
   that describes `lazy` says so. A web bundle split stays out of scope for the native runtime.
2. **A `lazy` component is a commitment to build late.** When the component is the `element` of a `Route` or the
   instance of a conditional branch, the compiler applies `mount="lazy"` to it. If that instance is not eligible for lazy
   building, the compiler reports a named diagnostic stating the reason (slot children, behavior, form role, context
   read, size observation, bare element branch) instead of building it eagerly without a word. Without `lazy` the
   ADR-087 rule is unchanged: eligible instances are lazy, the rest are eager, silently.
3. **An idle hint is available.** A `lazy` route the app expects to open next may be built at idle (the
   `mount="idle"` semantics of ADR-087 slice 6: one branch per turn, input handled between units), so the first
   navigation is instant and startup is still unpaid.
4. **Per-route data follows the route.** Static tables, strings and stylesheet tables (ADR-120) that only a lazy route
   uses are registered when the route is first built where that is safe; a table shared with an eager screen stays at
   startup. Requires ADR-120 slice 2; until then this item is a goal, not a behavior.
5. **A layout route with an `Outlet` slot** is the open case: the layout can stay eager with only its leaf routes lazy
   (the default of this ADR), or slot children could be built late. The first is chosen now; the second needs its own
   design because a slot host owns its children's lifetime (ADR-087, slot hosts).
6. **Every `lazy` thing follows the same contract:** initialization is deferred until the thing is needed, never code
   or bytes it does not use, and an optional pre-init at idle removes the first-use cost. The trigger differs by kind:
   a component or route is needed at its **first show**; an image is needed when its node **first meets the viewport**.
7. **`<img loading="lazy">`.** Today `loading`, `decoding` and `crossOrigin` are accepted and ignored
   ([html-aliases](../docs/specs/jsx-intrinsics-v1/html-aliases.md) section 3.4). With this ADR `loading="lazy"` on an
   `img` or `Image` defers the fetch, decode and GPU upload until the node first intersects the viewport (with a margin
   so it is ready as it scrolls in), as a browser does; the node reserves its layout from `width`/`height` meanwhile so
   nothing shifts. `loading="eager"` (the default, as in a browser) starts at mount. The detection reuses the viewport
   and parking state of ADR-087 and the `useIntersection` machinery of ADR-118, not a new observer. The idle pre-init uses the same spelling
   as components, `mount="idle"` (owner, 2026-12-09): the load starts when the scene is quiet, so the first scroll to
   the image finds it ready. The same contract is the goal for other deferrable resources (fonts, Lottie and
   map tiles, `resourcePolicy: "lazy"` in project config), each decided in its own slice.
8. **Behavior under fast scroll, long holds and release (images; the same shape applies to other lazy resources).**
   - *Fast scroll.* A woken image does not start loading while the scroll velocity is above a threshold; it starts after
     a short dwell inside the margin. An image that leaves the margin before its load starts is cancelled; a load already
     running finishes and fills the cache (cancellation is observed before a job starts, as in `IoExecutor`). The queue
     is ordered by distance to the viewport, nearest first, bounded by the I/O in-flight limit, and decode and GPU upload
     have a per-frame budget so a batch of new images cannot cause a hitch.
   - *Long hold.* The texture and decode caches must not thrash when one screen shows more images than the entry bound:
     the entries drawn in the current frame are pinned and the budget accounts for the visible working set. A failed
     image keeps a failed state with a backoff and is not retried on every wake. `loading="lazy"` requires a known size
     (`width`/`height` or `contain-intrinsic-size`) so a late load does not shift the layout (ADR-087 risks).
   - *Release.* A node that leaves the margin releases its GPU texture after a grace period and keeps the decoded RGBA in
     the LRU for a quick return; on platform memory pressure or when the app goes to the background every texture outside
     the viewport is dropped, then decodes if needed. Images are shared by content hash, so release means becoming
     evictable, not a per-node reference count. Decode runs at the target raster size, not the source size. The grace
     period, the velocity threshold and the dwell are measured, not guessed, before they are fixed.
   - `mount="idle"` loads go to a queue below viewport loads, stop while the scene is busy and share the in-flight limit.
9. **Measure before and after.** Time to first frame and resident memory of an app with many routes, with and without
   `lazy`, on the Linux box, recorded in `docs/design/performance-findings.md`.

## Implementation notes (2026-12-18; #1563)

- **Decision 1 (docs).** Every document that describes `lazy` now says lazy initialization, never code
  loading: [ADR-067](ADR-067-pending-ui-transitions-suspense-lazy.md) item 6 and its consequences,
  [react-core-coverage](../docs/reference/react-core-coverage.md), [pending-ui-v1](../docs/specs/pending-ui-v1.md)
  section 7, [router-shim-v1](../docs/specs/router-shim-v1.md), [jsx-subset-v1](../docs/specs/jsx-subset-v1.md),
  [ir-v1](../docs/specs/ir-v1.md) and [ir-v1-expr](../docs/specs/ir-v1-expr.md),
  [compiler-node-state](../docs/design/compiler-node-state.md) section 2.1, [compiler.md](../docs/design/compiler.md),
  [compiler-diagnostics-v1](../docs/specs/compiler-diagnostics-v1.md) section 3.4 and the `lazy` rows of the
  React compatibility references.
- **Decision 2 (commitment and diagnostic).** Lowering marks every instance of a `lazy` binding
  (`ir::Node::lazy`); `mark_lazy_branches` (`src/compiler/codegen/src/children/emit_lazy_branches.cpp`) builds an
  eligible conditional instance on first show and returns `TESSERA_LAZY_INELIGIBLE` with the first
  reason when a `lazy` instance is ineligible. Route elements are conditional branches after the
  router-shim rewrite, so the same rule covers them: `tests/unit/shim_router_lazy_tests.cpp` proves an
  eligible lazy route builds on first show, a lazy layout route (slot children) and a lazy leaf in a
  layout's slot content (slot content) report the diagnostic, and a plain ineligible route stays eager
  and silent. `tests/unit/codegen_lazy_tests.cpp` pins every reason on hand-built IR, including a bare
  element branch.
- **Decision 3 (idle hint).** The hint is the ADR-087 slice 6 spelling on the route element:
  `<Route path="/next" element={<Next mount="idle" />} />` lowers to a lazy conditional branch with the
  `idle` mount; codegen emits `idle_build()` and the owner's `UpdateTicket::idle` hook builds one waiting
  branch per idle turn. `shim_router_lazy` and `codegen_instances` pin it. Per-app "next route" hints
  beyond that attribute are not built.
- **Decision 5 (layout slot).** A layout route still stays eager (it has slot children), but an
  eligible conditional component instance written directly in its slot content is now a lazy branch
  of the caller, like a fixed conditional instance (`emit_composition.cpp`'s `emit_lazy_slot_branch`,
  `emit_lazy_branches.cpp`): its host node, callee `build()` and first prop push go to the caller's
  `build_branch_<n>()`, and the slot-host walk attaches it inside the callee's Slot parent on the
  first show or the owner's idle hook. `shim_router_lazy_tests.cpp` proves a lazy leaf route in a
  layout's slot content builds on first show and at idle; `codegen_lazy_tests.cpp` pins the slot-host
  matrix and `codegen_slot_runtime_tests.cpp` the runtime toggle. Still ineligible with a reason: a
  slot-content branch inside a list-item template (the item record owns its branch slots and has no
  late builder, reason "inside slot content of a list item"), and every callee-level reason
  (slot children, list, behavior, form role, size observation, context read, bare element branch).
- **Decision 4 (per-route data).** Inspected and deliberately left open. Generated component static
  name tables install at start-up through an `inline const bool` in each component header
  (`emit_static_names.cpp`); stylesheet tables are installed at start-up by the app with
  `AppHost::register_static_stylesheets` (`kStaticStylesheets`). Neither table carries a component or
  route identity, so the compiler cannot tell a route-only table from one shared with an eager
  screen, and a name table has no route-to-table mapping to defer to a branch builder. Deferring name
  installation is also not safe while a dynamic intern or blob parse at start-up can hold the same
  name first (the installer refuses a collision and the generated installer aborts). A lazy route
  defers its subtree, state, effects and first-build work, not static tables or strings; this needs
  the ADR-120 slice 2 work plus a route-to-data mapping and attribution of tables to routes.

## Consequences

- No new syntax: `lazy` already parses; only its meaning for `mount` changes. Existing apps that use `lazy` on an
  ineligible route start to report a diagnostic; the fix is to remove `lazy` or make the instance eligible.
- A hidden lazy route keeps its state once built (ADR-080); this ADR changes only when it is first built.
- Startup memory drops for every route that is eligible, and the diagnostic names the routes that are not.

## Alternatives rejected

- **Real lazy loading of code.** A native app is one binary; splitting adds a loader, a failure mode and a security
  surface for no memory a lazy init does not already save.
- **Keep `lazy` as a silent alias.** It misleads: the author believes startup is cheaper when it may not be.
- **Make every route lazy regardless of eligibility.** An ineligible instance owns state or lifetime the compiler cannot
  defer safely; the diagnostic is the honest answer.
