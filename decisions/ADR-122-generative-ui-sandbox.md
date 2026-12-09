# ADR-122: Generative UI: a sandbox that evaluates model-written TSX

- Status: **Proposed** (issue #1566; the first slice is owner approved 2026-12-09: TSX, not a JSON spec)
- Date: 2026-12-09
- Related: [ADR-040](ADR-040-generated-base-and-developer-class.md), ADR-050 services (`decisions/ADR-050/`),
  [ADR-067](ADR-067-pending-ui-transitions-suspense-lazy.md), [ADR-110](ADR-110-dom-browser-api-substitutes.md),
  [ADR-121](ADR-121-lazy-is-lazy-init.md), [compiler-wasm design](../docs/design/compiler-wasm.md) section 7,
  [IR spec](../docs/specs/ir-v1.md), [jsx-subset spec](../docs/specs/jsx-subset-v1.md)

## Context

An AI application wants to show an interface the model writes while it answers: a form, a table, a chart, a
card. Tessera already holds the parts: TSX with the subset rules, the IR, an evaluator that builds a `ui::Node`
tree **without compiling C++** (P2 of the Wasm preview: `parse -> analyze -> lower -> evaluator -> scene`, in
memory, no file, device, clock or locale), a small evaluator library that links only the IR (`tessera_ir_eval`),
and the `tessera-ui` library, which is itself TSX and already runs as component instances in the evaluator.

The question was which input the model writes: a JSON UI spec or TSX. A spec is smaller to read but a second
language with its own component catalog; TSX gives the model the whole Tessera ecosystem, including `tessera-ui`,
that it already knows from React.

## Decision

1. **The first slice takes TSX.** A `GenUi` component (name to be confirmed) owns a **sandbox** that takes TSX
   source text, parses and analyzes it with the subset rules, lowers it to IR and evaluates it into a scene
   subtree inside the running app. No C++ is generated or compiled; only a small state (the evaluator scope) is
   kept per instance.
2. **The subset is the first sandbox.** The TSX subset already has no arbitrary `import`, `require`, dynamic
   `import()`, `fetch`, clock, randomness or `window`; a handler acts on the instance's own state through
   the handler language. The evaluator is pure: no I/O. A rejected source is a diagnostic, never a partial tree.
3. **The sandbox object enforces limits and policy** on top of the language: a maximum source size, node count,
   depth (the snapshot caps of 65536 nodes and depth 64 are the ceiling), evaluation time per update, and update
   rate; an **allow list of components and attributes** (`tessera-ui` by default, narrowable by the host); no
   external URL attributes unless the host grants them; and an accessible name required on every interactive node.
   On any failure the previous tree stays and the host is told.
4. **Interaction returns through a named callback.** A generated handler can call `onAction(name, payload)`, a
   prop the host provides; it never reaches an arbitrary function. The host decides what the model sees back.
5. **Services come later, through the IR.** The IR already has the `callService` action and the services
   manifest (ADR-050). A later slice lets the sandbox be a **capability broker**: a generated `useService` resolves
   only services the host granted to this sandbox, each call is checked against an allow list, rate limited and
   logged, and the result is a value, never a handle. Until then a generated UI has no service access.
6. **Streaming is by keyed reconcile.** The model streams source; the sandbox re-evaluates the complete source it
   has so far (or the last complete top-level unit) and reconciles by key so only the changed part of the tree is
   rebuilt (the keyed list machinery exists). A partial tail that does not parse leaves the last good tree.
7. **Packages resolve at run time.** The sandbox needs the `tessera-ui` TSX (or its IR) as a package root of the
   embedded front end. Whether to embed sources or pre-lowered IR is decided by the size measurement of the spike.
8. **A sandbox has a lifetime, owned by the host, not by the widget.** In a chat the same message is rendered again many
   times with the same TSX (scrolling back, a window resize, reopening the conversation), so the sandbox cannot live
   and die with one `GenUi` node. A `GenUiHost` (one per app or window) owns the sandboxes, keyed by an instance id
   (the message or surface id). A sandbox moves through: *created* (source received), *compiled* (IR ready), *live*
   (scene built and evaluating), *dormant* (outside the viewport margin: the scene is parked or released, effects and
   timers are paused, in-flight service calls are cancelled, the state is kept), *evicted* (state and IR dropped, the
   source kept) and *disposed* (message deleted or conversation closed: effects cleaned up, granted services revoked,
   everything freed). The number of live sandboxes and the bytes of dormant ones are bounded, least recently used
   first, and an evicted sandbox rebuilds from its source on demand.
9. **Cache state and IR, do not recompile when a component scrolls back into view.** There are two caches. The
   **compile cache** maps a content hash (source text, the subset version, the `tessera-ui` version and the catalog
   or profile hash) to the lowered, immutable IR, shared by every instance of that source and bounded by bytes. The
   **state cache** keeps, per instance, the evaluator scope (the values of its `useState` cells and the keyed list
   state). When a dormant sandbox wakes (it comes back into the viewport margin, the ADR-087 `Dormancy` decision,
   which is also the lazy-init trigger of ADR-121) the tree is rebuilt from the cached IR and the cached state, with no
   parse, analysis or lowering; while it is still only parked the existing nodes are reused. Because the evaluator is
   pure, the restored state reproduces the same tree. A changed source has a new hash, so its old state is dropped
   rather than applied to different code. Nothing is cached while the source is still streaming, only the completed
   unit. Persisting the state snapshot across app restarts (a reopened conversation) is a later slice, size-capped.
10. **Spike before commitment.** Run `scene_preview` on TSX text inside a native app on a handful of `tessera-ui`
   components; record binary size, time to first scene and the components that do not evaluate yet. The evaluator
   gaps that block real UIs are listed in the issue: payload callbacks (inputs), dynamic inline style values,
   `CustomElement`, virtual collections and nested list templates.

## Consequences

- No new syntax for the model to learn; anything that compiles in a Tessera sample is a candidate.
- The front end (parser and analyzer) is linked into the app that hosts `GenUi`, which costs binary size, and it
  reads untrusted text: it needs input limits and a fuzz target for the sandbox entry point before any release.
- The evaluator becomes a production path, not only a preview path; parity with generated C++ is already its
  contract (the differential property of the IR spec), and the gaps above become user-visible limits.
- The sandbox object is also the place where later quotas, auditing and per-model policy live.
- The host-level registry makes memory predictable: IR is shared by content hash, state is small per instance, and the
  scene exists only while a sandbox is live or parked.

## Alternatives rejected

- **A JSON UI spec as the first slice.** A second language and catalog, a custom reader for the IR (the IR is
  written to JSON today, not read), and the model cannot use `tessera-ui` as it knows it.
- **Generating and compiling C++ at run time.** Out of the question on the sandbox and size grounds; the evaluator
  exists to avoid it.
- **Running the app's own services with no broker.** A generated UI must not hold ambient authority; the broker is
  the only way a service becomes reachable.
