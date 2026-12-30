# ADR-080: A conditional component instance keeps its state (keep-alive branch slots)

- Status: Accepted
- Date: 2026-11-28
- Area: compiler
- Issues: #231, #283
- Evidence: Accepted (owner, 2026-12-30, #283): the keep-alive conditional behavior is implemented and tested in [codegen_instances_runtime_tests.cpp](../tests/unit/codegen_instances_runtime_tests.cpp).
- Related: [element-transitions-v1](../docs/specs/element-transitions-v1.md) section 3.2,
  [compiler-node-state.md](../docs/design/compiler-node-state.md) section 2,
  [compiler.md](../docs/design/compiler.md) (React-like, not React-identical),
  [ADR-036](ADR-036-own-jsx-frontend-and-react-like-model.md). Issue: #283 (found while landing #231).
- History: Accepted (owner, 2026-12-30). Proposed (2026-11-28), then owner-gated: it makes an already normative sentence of element-transitions-v1 section 3.2 say what the engine does. The behavior below is already implemented and tested; accepting this ADR changes no code.

## Context

The spec says that without `presence`, a false condition destroys the node at once. The engine does
not do that for any conditional: codegen builds every branch subtree once, keeps it in a branch slot,
and attaches or detaches it by condition, so a hidden branch keeps its stable `node::N` id. For a
conditional **component instance** the instance object is a caller member whose host node moves in and
out of the slot, so its state, effects and refs survive every toggle. The runtime test
`codegen_instances_runtime` asserts that ("the instance state survived the toggle"). The spec sentence
was therefore already wrong for elements and contradicts the instance behavior.

## Decision

1. **Keep-alive for elements and instances alike.** A conditional instance keeps its state while the
   condition is false. There is no element/instance difference.
2. A hidden instance is detached from the tree: it is not drawn, not hit-tested and not in the
   accessibility tree, but it stays mounted, so effects do not re-run and cleanups do not fire on a
   toggle. A reset is a state change of the instance, or the `resetKey` of an `ErrorBoundary`; `key` outside
   a list is not supported (corrected at acceptance, 2026-12-30: the proposal said `key` remounts).
3. `presence` (AnimatePresence) is unchanged: it adds the `Exiting` state on top of a branch slot
   and does not depend on destroy-on-false.
4. This is a documented divergence from React (destroy and remount). Section 3 of compiler.md already
   states the model is React-like, not React-identical; the divergence is listed there.

## Consequences

- A half-filled form inside a conditional survives a hide and re-show. Ports of React code that rely
  on a reset by unmount must reset the state explicitly (a port note in react-compat.md).
- No node or instance is created or destroyed per toggle, which suits the no-hidden-allocation frame
  rule and keeps node ids stable for automation.
- Memory for a never-shown branch is paid once at build time; a large rarely shown subtree is a cost
  the author controls by splitting it into a lazily mounted route or list.

## Alternatives

- **Destroy on false (React-compatible).** Rejected as the default: it needs the branch-slot path for
  instances re-architected so the instance owner tears down and rebuilds on each toggle, runs
  `useEffect` cleanups per toggle, allocates per toggle, and `codegen_instances_runtime` flips to
  "state resets". If the owner chooses it, those are the changes, and the element sentence changes too.
- **Per-use opt-in** (`<Card keepAlive={false}>`). Rejected for V1: two lifetimes per construct, and a
  reset is already expressible as a state change.

## Amendment (2026-12-04): a branch is built on its first show

Keep-alive describes what happens after a branch has been shown. It does not oblige the engine to build
a branch that has never been shown, and React does not either: `{page === 1 && <Messages />}` creates
nothing until the condition first holds. For the conditional component instances that are safe to build
late, codegen now builds the branch on its first show and keeps it from then on, so hiding and showing
it still reattaches the same nodes with the same ids and the same state. Other branches stay eager.
Details and limits: [compiler-node-state.md](../docs/design/compiler-node-state.md) section 2.1;
measurement: [ADR-087](ADR-087-dormant-subtrees-and-windowing.md), implementation notes, slice 6.

What changes for an author: effects and observable subscriptions of the instance start at the first
show instead of at construction. A page that needs to be ready before it is shown asks for it
explicitly (a follow-up option, see ADR-087 slice 6), it does not rely on construction order.

## Follow-up

- Done: the owner accepted keep-alive (2026-12-30), element-transitions-v1 section 3.2 says so, and the
  port note for the reset-by-unmount idiom is in
  [react-compat.md](../docs/specs/jsx-intrinsics-v1/react-compat.md) section 3.
