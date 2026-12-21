# ADR-151: `startViewTransition` in a handler: an implicit `ViewTransitionHost` service

- Status: Accepted
- Date: 2026-12-21
- Area: compiler
- Issues: #1311, #1811
- Evidence: `WindowHost::start_view_transition` and `AppHost::start_view_transition` exist and are tested ([`window_view_transition.cpp`](../src/app/window_view_transition.cpp)); the analyzer already names `startViewTransition` as the one accepted animation call ([ADR-090](ADR-090-no-imperative-animation-apis.md)) but no rule lowers it. Timers set the precedent for a built-in host that a handler reaches without a developer manifest: `setTimeout` lowers to the implicit `svc::timer_host` requirement ([`timer_lowering.cpp`](../src/compiler/lowering/src/timer_lowering.cpp), [ADR-104](ADR-104-timers-and-async-in-effects.md)).
- Related: [ADR-035](ADR-035-view-transitions.md), [ADR-050](ADR-050/README.md), [ADR-090](ADR-090-no-imperative-animation-apis.md), [ADR-104](ADR-104-timers-and-async-in-effects.md), [ADR-139](ADR-139-element-transitions.md); spec [`view-transitions-v1.md`](../docs/specs/view-transitions-v1.md) section 3.1.

## Context

A TSX author can start a window-wide transition only from developer C++. The spec's DSL form is `startViewTransition(() => setTheme(next), { effect, duration, ... })`. The update must run at a tick boundary inside the transition, so generated code cannot just call the setters first. It needs a way to hand the update to the window.

## Decision

1. **Source form.** A statement in a handler body: `startViewTransition(update, options?)`. `update` is a parameterless arrow whose body is the same statements a handler accepts (setters, `if`, `for...of`); an `async` update, a non-arrow argument or any other construct is a compile error. `options` is an object literal with literal values: `effect` (`"crossfade"`, `"circle-reveal"`, `"wipe"`, `"slide"`), `origin` (`"pointer"` or `"center"`), `duration` (a number of ms or `"fast"`, `"normal"`, `"slow"`), `easing` (a CSS easing string) and `reducedMotion` (`"skip"` or `"crossfade"`). The returned handle (`finished`, `skip()`) is not part of this slice; binding the result is rejected by name.
2. **IR.** One action kind, `viewTransition`: `then_actions` is the update, `method` the effect id, `target` the origin, `duration_ms`, `easing` and `callee` (the reduced-motion choice). Unset fields keep the spec defaults, and an action that never uses the kind is byte-identical to the IR before it.
3. **Host access.** Lowering adds the implicit requirement `svc::view_transition_host` of type `tessera::appfw::ViewTransitionHost` (registry id `tessera.view_transitions`), exactly as timers add `svc::timer_host`. The interface has one method, `start(std::function<void()> update, const ui::animation::ViewTransitionSpec&)`. A window scope provides it; a harness that provides none runs the update inline, so a component never needs the window to be correct.
4. **Generated code.** `if (auto* host = std::get<ViewTransitionHost*>(services_)) { host->start([this] { <update> }, spec); } else { <update> }`. The update marks state dirty like any handler body; the host calls it at the tick boundary the controller chooses.
5. **Designer and evaluator.** The interpreter runs the update inline and reports the spec in its trace, so a preview matches native state and never animates a transition it cannot render.

## Consequences

- No new developer manifest entry and no new hook; the call is accepted in the one place ADR-090 already allows.
- The update runs later than the handler returns (at the tick boundary), so a statement after `startViewTransition` in the same handler sees the old state. The spec documents this (section 4), and the analyzer warns when a later statement reads state the update writes.
- The handle (`finished`, `skip()`) is a later slice and needs a completion route through ADR-124.

## Alternatives considered

- **A developer-declared service with a callback method:** needs a callback parameter type in the services manifest and makes every app declare a framework service.
- **Run the setters first and only animate the swap:** the old image would already show the new state, which defeats the transition.
- **A `useViewTransition()` hook returning the function:** more surface for the same call, and ADR-090 already names `startViewTransition` as the call.
