# Router shim: `react-router-dom` over `NavController`

Status: design note for issue #549 (ADR-058 section 5 step 3). The normative text is
[`router-shim-v1.md`](../specs/router-shim-v1.md); this note is the why. Terms: a **shim** is a
class B package of [ADR-058](../../decisions/ADR-058-react-vite-port-compatibility-tiers.md): the npm
import specifier and a documented API subset are kept, the implementation is native. A **coverage
table** is the spec's list of names with a status, and the front end's only opinion about a shim.

## Problem

A React + Vite project almost always routes with `react-router-dom`. Tessera already has the engine:
`RouteTable` (patterns, typed params), `NavController` (push, replace, back, a published route
`Observable`), deep links and restore ([`navigation-v1.md`](../specs/navigation-v1.md),
[`navigation.md`](services/navigation.md)). What a port lacks is a TSX surface, so every ported
component that calls `useNavigate` stops at an unresolved import.

## What a port keeps, what it edits

React Router is a component tree that *declares* routes (`<Routes><Route .../></Routes>`) and hooks
that *read* the location. Tessera keeps routes as data in the app root (`RouteTable`, one controller
per window) and components talk to the controller through a service. The shim bridges the two without
emulating a browser history:

| React Router idea | Tessera meaning |
|---|---|
| `navigate(to, { replace })` | `RouterService.push` / `replace`: the controller's request, committed at the frame boundary |
| `navigate(-1)` | `RouterService.back`: the controller's back, in its section 10.1 priority |
| `navigate(1)` | `RouterService.forward`: the controller's forward history |
| `<Routes>`, `<Route>` | a route-switched child over the pattern of the active route; a nested `<Route>` is a layout over its descendants' patterns and `<Outlet>` is the layout's children slot (decision 9) |
| `useLocation` | a render-time read of the route observables; `useParams` is one keyed observable read per name (decision 10) |
| `<Link>`, `<NavLink>` | rewritten to `a href` (ADR-059 group B, #542): one behaviour for `a href` and `Link`; `NavLink` adds the active state (decision 8) |
| `BrowserRouter` and the other providers | deleted: the app root provides the controller |

## Decisions

1. **The first slice is the hook that lowers onto what exists.** `useNavigate` is
   `useService<RouterService>()` plus a handler-only service call (ADR-050 section 3.1, issue #177).
   No IR kind is added, the rules already forbid a call while rendering (as React Router does), and the
   preview evaluator already records service calls. Everything else in the table needs a render-time
   read of an observable, which the services manifest reserves (`observables`, ADR-050 open question 6)
   and does not yet implement; pending names are therefore *recognised* and rejected with the form to
   write meanwhile, never accepted and mis-lowered.
2. **A rewrite pass, not a new analysis.** `expand_shims` (`src/compiler/analyzer/src/shim_expansion.cpp`)
   runs where custom-hook expansion runs, before the rules. It checks imports against the coverage
   table, rewrites `useNavigate` to `useService` and `navigate(...)` to a method call, and removes the
   shim import (the package has no source to resolve). Rules, lowering and code generation see an
   ordinary component, which keeps preview and native in lockstep (ADR-036 item 4).
3. **The interface is not the controller.** `RouterService` (`include/tessera/appfw/router_service.hpp`)
   has `push`, `replace`, `back` and `last_error`. `NavRouterService` adapts a `NavController`; a test
   registers a recording fake and an app may register a guard. A refused request (unknown path,
   invalid param) is recorded as `last_error()`, because `navigate` in React Router is
   fire-and-forget and a handler cannot catch. A full stack is not a refusal: the push drops the
   oldest entry above the root ([navigation-v1, section 2](../specs/navigation-v1.md#2-stack-model)).
4. **The service is built in.** `RouterService` is visible to `useService<T>()` without a
   `ui/services.json` entry (`builtin_services.hpp`); a manifest entry with the same name wins, which is
   how a project substitutes its own interface.
5. **`navigate` is dropped from an effect's dependency list.** React lint rules ask for it; here it is a
   service binding, not a value, so the pass removes it and the exact-dependency check runs on what
   is left.
6. **Never silent.** Two codes: `TESSERA_SHIM_UNSUPPORTED` (outside the table, hint names the
   replacement), `TESSERA_SHIM_FORM` (a covered name in a form outside the table, such as
   `navigate(2)` or a location object).

7. **The app root owns the route table; `<Routes>` selects, it does not declare.** One `RouteTable`
   and one `NavController` per window live in C++ (`navigation-v1.md` section 1, ADR-058 section 5),
   which keeps deep links, restore, guards, typed params and the back stack in one place. A port's
   `<Route path>` is therefore a reference to a table pattern, compared with the published pattern of
   the active route (`RouterService::pattern()`), never a second declaration the compiler would have to
   keep in step with C++. The cost is that a path with no table row is caught by the controller at run
   time, not by the compiler; accepted, because the table is C++ the front end does not read.
8. **`NavLink` is a `Link` plus a conditional class, folded at compile time.** `to` and `end` are
   static, so the match (equal, or prefix at a `/` boundary) becomes an expression over the
   `pathname` observable; there is no run-time matcher to test or to drift from react-router's rule.
   Only `isActive` exists (no pending state: there is no route loader). A plain `NavLink` gets the
   `active` class, because react-router ports style it by that name.

9. **Nested routes are flat rows; `Outlet` is the existing `children` slot.** The table stays flat
   (typed params, guards and deep links all key on one pattern per row), so a nested `<Route>` is a
   *view* over rows: the child's full pattern is the parent's joined with its relative path, an index
   route is the parent's pattern, and a route with children is a layout shown for its own pattern and
   every pattern beneath it. The layout is an ordinary component with `children: Children` and
   `<Outlet />` is rewritten to its `{children}`, with the matching branch passed as the layout
   element's children. Nothing new is needed in the IR or the compiler core: the slot, conditional
   children and composition already exist, and the rewrite is local to the shim pass. The cost is that
   an `Outlet` and its layout are tied by the component declaring the slot, not by a route context
   (`useOutletContext` is decision 11).

   *Bare slot branches (#1162, closed).* Each matching child is a bare conditional directly in
   the layout element's children — the slot content itself; there is no wrapper `View` (the
   pre-#1181 shim emitted one because codegen deferred a conditional in slot content). Codegen
   now keeps a conditional or list slot child in the caller's branch slot / `apply_list_<n>()`
   and attaches it inside the callee's Slot parent at the callee's Slot index
   ([`compiler-node-state.md`, section 3](compiler-node-state.md#3-keyed-list-of-instances)):
   `&&`, ternary (`cond ?` / `!cond ?`), a conditional component instance and a bare list all
   work directly in a static or per-item instance's slot, for the `children` slot and for named
   slots, with dynamic siblings of the callee's Slot tracked live (#1180). The shapes that stay
   rejected by name are the ones with no slot position to attach at: a conditional or looped
   `Slot` node itself, a multi-root callee with a `Slot` root (ADR-133 M4), a conditional list
   template (`cond && items.map(...)`), and a lazy slot-host branch
   ([`pending-ui-v1.md`](../specs/pending-ui-v1.md) section 7).

   *Lazy route elements (ADR-121).* `lazy` is lazy initialization, never code loading. A route
   element is an ordinary conditional branch, so an eligible component builds on its first show
   (ADR-087 slice 6); `mount="idle"` on the element pre-builds that branch from the owner's idle
   hook, and an ineligible `lazy` instance (slot children of a layout, a behavior, a form role, size
   observation, a context read, a bare element branch, or a leaf in a layout's slot content) is
   `TESSERA_LAZY_INELIGIBLE` with the reason instead of a silent eager build. No route-specific
   compiler code exists.
10. **`useParams` is a keyed observable, not a record.** The route's params differ per row, so no
    fixed member or hand-written record type can carry them. The services manifest gains one
    additive field, `observables[].keyed`: the accessor takes a string key and TSX reads
    `useObservable(router.param("id"))` with a literal key, which also keeps the dependency of every
    read static (one observable, one dirty bit, per name). `NavRouterService` owns one string
    observable per key, created on first use and updated at the frame boundary with the rest of the
    location. Values are strings as in react-router; a typed read stays on the C++ side. A literal
    key keeps the manifest shape (no dynamic subscription, no record) and the change is additive in
    services-manifest-v1 and ir-v1 (an optional `key`), so neither needs a new version.

11. **`useOutletContext` is a synthesized static context, not a prop and not a store.** React
    Router's `<Outlet context={v} />` hands a layout-local value (the layout's props, state or hooks)
    to whichever screen renders under it, and the screen reads it with `useOutletContext<T>()`. Three
    ways were weighed:
    - *A prop on the matched element* is rejected: the matched `element` is written in the app root's
      `Routes`, so the expression would have to be evaluated there, where the layout's state does not
      exist; and the shim cannot add a prop to a screen component it does not own.
    - *A store or service* is rejected as the general answer: it moves a layout-local value into
      global state and needs the user to declare a service for what is one expression. It stays the
      advice for data that really is app-wide.
    - *The ADR-066 item 5 static context* fits: the layout's `<Outlet context={v} />` lowers to
      `<OutletContext_T.Provider value={v}>{children}</OutletContext_T.Provider>` and the screen's
      `useOutletContext<T>()` lowers to `useContext(OutletContext_T)`, where the shim synthesizes one
      module-scope `createContext<T>(default)` per distinct `T`. A context needs no new IR (an
      `environment` with a `context:` provider).
    The blocker is not the lowering but delivery: a context value is *pushed* by the providing
    component into the instances it owns (`set_environment_<name>`), and the screen under an Outlet is
    slot content, an instance owned by the caller (the app root), so the layout cannot reach it. The
    codegen slice is therefore a push through the slot (the slot content's instances get the provider
    chain of the component that renders the slot, as they get its place in the tree), plus a default for
    `T` (a `useOutletContext` read with no provider needs the record's zero value) and the
    `TESSERA_SHIM_FORM` rules.

    *Landed (#1170).* Three concrete choices. (1) `<Outlet context={ctx} />` names a typed const of the
    layout (`const ctx: Row = { ... };`): a JSX attribute has no type, and the provider value has to be
    a record literal, so the shim copies the const's initializer into the provider and takes `Row` from
    the annotation. (2) The default is the zero value of `T` (`""`, `0`, `false`, a record of those),
    which needs `T` declared in the file that reads it or imported from the file that declares it
    (#1187 item 1: the drivers bind the declaring record's cloned shape before expansion, and both
    the read and the provider canonicalize to the declaring record's name, so the two files
    synthesize the one `OutletContext_T` and the lowering's project-wide record table resolves the
    type); its members are `bool`/`int`/`float`/`string`
    (and, from #1187, `color` as transparent and `length` as 0, with optional members of any type
    left absent); anything else is `TESSERA_SHIM_FORM`. (3) Delivery is a sink registry, not a runtime
    walk: a component whose provider wraps its own `{children}` slot gets `on_slot_context_<Ctx>(sink)`;
    the caller, which owns the slot content and so knows its consumer instances, registers one sink per
    context that calls their `set_environment_<name>`. The sink runs once at registration and on each
    of the layout's `apply_props()` after that; a nested layout of the same context shadows the outer one
    for its own slot content. A consumer reached only through an intermediate component's own children
    forwards instead (issue #1187 item 2): the intermediate exposes `set_forwarded_<Ctx>`, stores the
    last value it received, and its own `apply_props()` re-delivers it — a direct leaf is set in that
    pass, a further intermediate gets its own `set_forwarded_` call, one hop per level. The nearest
    provider still wins: delivery stops at a component that provides the context over its own slot.

## Alternatives rejected

- **A history API emulation** (`window.history`, hash routes): there is no DOM (ADR-058 class D) and
  the controller already has the semantics React Router approximates.
- **`navigate` as a first-class IR action**: a closed IR (ADR-036) would grow for one package; the
  service call is the existing extension point.
- **Lowering `<Routes>` first**: it is the headline feature but needs the render-time read of the route
  observable; shipping the hook first gives ports a compiling `navigate` today and keeps the table
  honest about the rest.

## Deep link and restore

They are controller features and need no shim: a deep link installs through `install_deep_link`, a
restore through `NavRestoreStore`, and `RouterService` navigates on whatever stack they produced
(`appfw_router_service_tests` covers the cold deep link then `back`).

## Open

- Outlet context across files, nested consumers and wider defaults (#1187): `T` must be declared where it is read.
- A relative top-level `<Route path>` resolves against `/` (the app root's `Routes` has no parent route).
- `aria-current="page"` on an active `NavLink` is emitted (#1125); no platform bridge maps
  `State::Current` yet (Android has no equivalent node-info field).
- `navigate(n)` for `n < -1` could lower to `pop_to`; not decided, rejected with a form hint today.
