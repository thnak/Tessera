# Design-time decision register

One living entry point for design-time decisions. [decisions/README.md](../README.md) holds the
ADR index, metadata schema and status rules; the [register index](README.md) links every
area. The generated block lists every ADR whose metadata `Area` is `design-time`, grouped by status,
with supersede/amend links already resolved (do not chain-walk superseded decisions). The
block is maintained by `python3 -B scripts/gen_adr_index.py --write` and checked by the
`decisions` gate; never edit it by hand.

<!-- generated:register-decisions:start -->
### In force

- [ADR-037](../ADR-037-self-contained-wasm-designer.md) — Self-contained Wasm designer engine with picker and style editing — **Implemented**.
- [ADR-045](../ADR-045-browser-hosted-studio.md) — Browser-hosted designer studio and a stdio MCP adapter — **Implemented** (amended by ADR-054, ADR-055).
- [ADR-054](../ADR-054-studio-front-end-react-vite.md) — The studio front end is a React 19 + Vite application over the static Wasm host page — **Implemented** (amends ADR-045).
- [ADR-055](../ADR-055-studio-mock-services.md) — Design-time mock services are TypeScript project files run in a sandboxed studio worker — **Implemented** (amends ADR-045).
- [ADR-060](../ADR-060-studio-services-in-web-workers.md) — Studio services run as Wasm modules in Web Workers behind one UI-agnostic protocol — **Accepted**.
- [ADR-062](../ADR-062-studio-dock-library-flexlayout-react.md) — The studio dock uses flexlayout-react behind our own layout model — **Implemented**.

### Proposed

- [ADR-122](../ADR-122-generative-ui-sandbox.md) — Generative UI: a sandbox that evaluates model-written TSX — **Proposed** (amended by ADR-140).
<!-- generated:register-decisions:end -->

## Open questions and recorded decisions

The entries below are the `Open questions` sections of the design-time specs and design notes,
copied from the old repo-wide register. `_resolved_` marks a recorded V1 decision;
`_DEFERRED_` marks a decision that waits on the stated trigger; `_superseded_` points at a
later ADR. Answer the question in its source document first, then update its entry here in
the same change, or record an ADR and link both places.

**[`docs/specs/designer-protocol-v1.md`](../../docs/specs/designer-protocol-v1.md#14-open-questions-no-decision-yet)**

- **specs/designer-protocol-v1.md#1** — No open question; both recorded defaults stand (no state snapshot/restore, host required), and the owner may revise them without a protocol change. _resolved; designer-protocol-v1.md section 14; ADR-037._

**[`docs/design/designer.md`](../../docs/design/designer.md#10-open-questions)**

- **design/designer.md#1** — No budget yet: the first CI Wasm build records module size and first-frame time, then ADR-037 fixes the number. Trigger: Big Step D smoke test in CI. _DEFERRED; ADR-037 (budget unset); designer.md section 9._
- **design/designer.md#2** — Preview applies an IR diff against the last good IR; C++ diffs stay out of the preview loop (native hot reload just rebuilds). _resolved; designer.md sections 2.1 and 4; devtools-protocol-v1.md section 4._
- **design/designer.md#3** — already decided: V1 preserves only the selection; component state restarts at initial values and state.patch is a later minor protocol change. _resolved; designer-protocol-v1.md section 14 (State)._
- **design/designer.md#4** — Not pinned: choose the Dawn revision and minimum WebGPU feature set when the surface first runs. Trigger: Big Step D start, first WebGPU frame in CI. _DEFERRED; ADR-002; ADR-037._
- **design/designer.md#5** — V1 previews a single viewport; a second window or multi-device view waits for the multi-window HAL. _resolved; designer.md section 5 (one canvas); Big Step F._
