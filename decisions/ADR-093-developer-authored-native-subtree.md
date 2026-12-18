# ADR-093: Developer-authored native subtree for a component of known anatomy

- Status: Implemented
- Date: 2026-12-06
- Area: rendering
- Issues: #1298, #1393
- Evidence: [context.hpp](../include/tessera/element/context.hpp) and the `src/element/` custom-element runtime implement the developer-authored native subtree.
- Related: [ADR-028](ADR-028-custom-native-elements.md) (custom native elements),
  [ADR-040](ADR-040-generated-base-and-developer-class.md) (generated base and developer class),
  [ADR-047](ADR-047-component-library-layers-and-design-language.md) (item 3: parts), [ADR-086](ADR-086-symbols-not-strings.md) (symbols),
  [`component-parts-v1.md`](../docs/specs/component-parts-v1.md),
  [`custom-elements-v1.md`](../docs/specs/custom-elements-v1.md),
  [`perf-fusion-slice0.md`](../docs/design/perf-fusion-slice0.md), issues #1393 and #1298.

## Context

A developer who knows a component's behaviour and anatomy in advance (a table cell, a badge, a gauge
whose parts never change) can often draw and lay it out with far less machinery than the generic path:
one measure, one paint record, no per-part style resolution. Three mechanisms exist today and none gives
that:

- **A custom native element** (ADR-028) is a hand-written C++ renderer, but it is a *new element*, not
  a stand-in for the subtree of a component. Inside it the author's parts are invisible to selectors,
  `::part()`, the accessibility tree and automation unless `on_semantics` re-declares them by hand.
- **The developer class** (ADR-040) supplies `bind::` members; it cannot change how the subtree is built.
- **Fusion** (#1298) removes wrappers by compiler proof. Its slice 0 measured an upper bound of 7-18%
  on the heavy probes and about 0 on a scoped frame ([`perf-fusion-slice0.md`](../docs/design/perf-fusion-slice0.md)),
  under its 25% bar, so a runtime that keeps *logical elements over one physical node* is not being
  built on speed grounds.

A second finding from reading the tree: ADR-028 is Accepted, and the compiler side exists (the IR
node kind, `ui/elements.json` parsing, `ElementKind::CustomElement`), but **the runtime half does not**: there
is no `tessera::element::CustomElement` base class, no registry and no lifecycle in `include/` or `src/`.
Option B below therefore builds on a runtime that still has to be written.

The slice 0 point decides what this ADR may assume: **there is no logical/physical split in the runtime**,
and the performance case alone does not justify building one.

## Options

**A. Logical elements over one developer-owned physical node.** The component keeps its TSX body as the
anatomy; a developer class implements measure, layout, paint and hit-test for the whole subtree; the
runtime answers selectors, a11y, automation and bubbling from the logical tree. Complete, but it is
exactly the split #1298 declined to build, plus a second contract to verify against the generated tree.

**B. A custom element that declares its parts.** Keep ADR-028's element and close its three gaps with
data, not a new runtime layer: the element's manifest lists named parts with a rectangle callback, and
the engine exposes each as a lightweight *part proxy* for `::part()` styling (computed style only), for
the accessibility tree and for automation ids. No logical tree, no composite node; the parts are
leaves the element reports, not nodes the framework owns.

**C. Author-asserted fusion.** A TSX attribute tells the compiler to fold a wrapper whose proof the
author vouches for. Needs the composite runtime of A to exist; rejected for the same reason.

## Decision

Take **B** and defer A and C until a measurement justifies a logical/physical split.

1. **Declaration.** A component marks a subtree `native="Name"`, naming an entry of `ui/elements.json`.
   The compiler replaces that subtree's physical build with the custom element and keeps the *static*
   part names written in the TSX body as the element's part list (ADR-086: symbols, not strings).
2. **Contract.** The compiler checks that the element class implements a part rectangle for every
   declared part (a missing one is a compile error, like a missing `bind::` member, ADR-040). The
   element supplies measure, paint and hit-test; the engine supplies selectors, a11y and automation
   for the parts from the declared list.
3. **Equivalence is a test, not a promise.** For a component that ships both a TSX body and a native
   subtree, a test builds each and compares layout boxes, draw list bytes, accessibility tree and hit
   tests (the harness #1298 designed). The TSX body is also the fallback for the Wasm preview and for
   any build without the element.
4. **Limits.** No RTTI, no hidden allocation and no UI-thread blocking on the element's hot path
   (ADR-028 already requires this); part proxies live outside `ui::Node` so `kNodeSizeBudget` holds.

## Consequences

- One extension story: custom elements, now able to stand in for a subtree, instead of a third mechanism.
- The parts are leaves the element reports, so a selector cannot reach *inside* a part, and
  `:nth-child` over a native subtree has nothing to count. Both are documented limits.
- If a later measurement justifies A, B's part list and declaration are its anatomy contract, so B is
  not thrown away.

## Alternatives considered

- **A** and **C** above, rejected for now on the slice 0 measurement.
- **Virtual interface hooks on every generated node** (measure/paint overrides per logical element):
  a vtable per node and a second override surface, against ADR-040's rationale for a base class.

## Settled points

1. **Part geometry is push, not pull.** After layout the element writes a small table of part rectangles
   (plain data, one entry per declared part, owned by the framework, no allocation after attach). Hit
   testing, `::part()` styling, the accessibility tree and automation read the table; none of them calls
   into the element per query. A pull callback would put a virtual call on the hit-test and a11y paths
   and would let element code run inside the passes the hot-path rules protect. Not measured, because the
   runtime does not exist; the prototype checks that the table stays under one cache line per few parts.
2. **A native subtree is one scene node, so parking and windowing need no new rule.** The custom element
   node parks and windows like any node (ADR-087); its parts are table entries, not nodes, so there is
   nothing inside it to park. On park the element gets a cheap `on_park`/`on_unpark` pair: state is kept
   (a kept-alive branch keeps its caches), and it may drop offscreen render targets it can rebuild.
3. **Prerequisite, not scheduled here.** The ADR-028 runtime half (base class, registry, lifecycle,
   normalized input, semantics) must exist first. This ADR adds only the part list, the `native`
   declaration, the compile-time coverage check and the equivalence test on top of it. Opening and
   scheduling that runtime work is a separate decision.
