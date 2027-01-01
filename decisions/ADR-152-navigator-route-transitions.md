# ADR-152: `<Navigator>` sets the route-transition policy of a window

- Status: Accepted
- Date: 2026-12-21
- Area: compiler
- Issues: none
- Evidence: the controller already reports every committed push, pop and replace through a transition hook, and `NavViewTransitionBridge` turns it into a host view transition ([`navigation_transition.hpp`](../include/tessera/app/navigation_transition.hpp)); [ADR-151](ADR-151-start-view-transition-in-handlers.md) gives generated code an implicit `ViewTransitionHost`; the shim pass already rewrites react-router elements at compile time ([`shim_expansion.cpp`](../src/compiler/analyzer/src/shim_expansion.cpp)).
- Related: [ADR-035](ADR-035-view-transitions.md), [ADR-105](ADR-105-router-guards-and-query.md), [ADR-139](ADR-139-element-transitions.md), [ADR-151](ADR-151-start-view-transition-in-handlers.md); specs [navigation-v1](../docs/specs/navigation-v1.md) section 7, [router-shim-v1](../docs/specs/router-shim-v1.md).

## Context

Navigation is declarative: a `RouteTable`, a `NavController` and, in TSX, the react-router shim
(`Routes`, `Route`, `useNavigate`). The controller already reports every committed push, pop and
replace through a transition hook, and `NavViewTransitionBridge` turns that into a host view
transition, but no TSX surface chooses the effect. [navigation-v1](../docs/specs/navigation-v1.md)
section 7 and [ADR-139](ADR-139-element-transitions.md) already name a `Navigator` with a
`sharedElements` prop; it did not exist.

## Decision

1. `<Navigator effect duration easing sharedElements>` wraps (or sits beside) `<Routes>`. It is a
   compile-time policy, not a runtime component: the shim pass rewrites it to a `Fragment` and adds
   a mount effect `router.set_transition(effect, durationMs, easing, sharedElements)` to the
   component that holds it. The effect needs no new IR kind: it is an ordinary `callService` of
   `RouterService`, which gains the method `set_transition`.
2. Options are literals: `effect` is `none`, `crossfade` (default), `circle-reveal`, `wipe` or
   `slide`; `duration` is milliseconds or `fast`/`normal`/`slow` (default 320 ms); `easing` is a CSS
   easing string (default ease-in-out); `sharedElements` defaults to `true` (ADR-139 item 6).
   Anything else is `TESSERA_SHIM_FORM`; a second `Navigator` in one component is the same code.
3. `NavRouterService` implements it: it installs the controller's transition hook, and the hook
   starts the window's `ViewTransitionHost` (ADR-151) with the spec. `effect="none"` removes the
   hook. Without an attached host (a headless harness) the call is a no-op and routes change
   without animation.
4. `Navigator` is an intrinsic of the shim pass, not an import. A component the module declares or
   imports under that name wins over it.

## Consequences

- A TSX app gets animated navigation by adding one element; the C++ bridge stays for apps that
  drive the controller from C++.
- The policy is per window (one controller per window), matching the rest of the router.
- A route overrides the effect with `<Route effect>` (added 2027-01-01, #1910): a mount effect
  `router.set_route_effect(pattern, effect)`. A push or replace takes the destination route's
  effect, a pop the leaving route's, so a screen goes out with the effect it came in with (the
  effect only: `slide` has no direction, so it moves the same way both times). Duration, easing and
  shared elements stay per window.
- Alternatives rejected: a library component (it would need a services-aware library path and a
  generated registry entry for what is a configuration call); a runtime `useNavigator()` hook
  (no value over the element, and it would not be visible next to the routes it configures).
