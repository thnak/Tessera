# Router shim v1 (`react-router-dom` subset)

Status: draft, implemented (`useBlocker`, `useSearchParams`, `Navigate`: issues #1528 and #1529, ADR-105; issue #549, ADR-058 section 5 step 3; nested routes, `Outlet` and `useParams`, issue #1118). Rationale:
[`design/router-shim.md`](../design/router-shim.md). Terms: **shim** and **coverage table** as in the
design note.

## 1. Package

A shim is an ordinary package ([`package-manifest-v1.md`](package-manifest-v1.md)): a directory with a
`tessera-package.json` and typings, mapped in `tessera.json`.

```json
{ "packages": [{ "name": "react-router-dom", "root": "packages/react-router-dom", "version": "^0.1.0" }] }
```

`packages/react-router-dom/index.d.ts` is the published typing: only names of the coverage table are
declared, each with an `@status`. The specifiers `react-router-dom` and `react-router` name the same
table. The front end owns the specifier whether or not the project maps it, so the diagnostics below
do not depend on the mapping; the mapping gives the editor the typings.

## 2. Coverage-table format (shared by every shim)

One row per exported name: **Name**, **Status** (`supported`, `unsupported`), **Form** (the
accepted spelling), **Lowering** (what it becomes). A name absent from the table is
`TESSERA_SHIM_UNSUPPORTED`. The table's data lives in `src/compiler/analyzer/src/shim_table.cpp`; this
spec and that file are the same facts and the shim tests name every row.

| Code | When | The message always carries |
|---|---|---|
| `TESSERA_SHIM_UNSUPPORTED` | an imported name that is outside the table or has status `unsupported` | the replacement or the section to read |
| `TESSERA_SHIM_FORM` | a supported name written in a form outside the table | the accepted form |

## 3. Coverage table

| Name | Status | Form | Lowering |
|---|---|---|---|
| `useNavigate` | supported | `const navigate = useNavigate();` at the top of a component | `useService<RouterService>()` |
| `navigate(to)` | supported | one expression argument, a path string | `navigate.push(to)` |
| `navigate(to, { replace })` | supported | `replace` as a boolean literal, no other option | `.replace(to)` or `.push(to)` |
| `navigate(-1)` | supported | exactly `-1`, no options | `navigate.back()` |
| `navigate(1)` | supported | exactly `1`, no options | `navigate.forward()` |
| `Routes`, `Route` | supported | `<Routes>` holding `<Route path="/p" element={<X />} />`, `path` a static pattern of the app root's `RouteTable` (relative or absolute; a relative one resolves against the parent route, and at the top against `/`; absolute-under-parent when nested), `element` a JSX element; `<Route index element>` and `<Route path element>` with nested `Route` children (a layout, `path` optional); a literal `effect` on a route that has a `path` or is an `index` (the `Navigator` effect names, applied to that pattern only: a push or replace to it and a pop out of it use it instead of the `Navigator`'s, `none` skips the animation, and without a `Navigator` it does nothing; it records `router.set_route_effect(pattern, effect)` at mount); a `className` static string on a non-spliced `Routes` (issue #1237) | a `Fragment` (a `View` when `Routes` is the root or sits in an expression) of `tesseraRoutePattern === "/p" && <X />` children over `useObservable(router.pattern)`; the `className` is the wrapper `View`'s class; a layout shows for every pattern beneath it and receives the matching child as its children (section 4.1) |
| `Navigator` | supported | `<Navigator effect="slide" duration="normal" easing="ease-in-out" sharedElements={false}>` holding the `<Routes>`; the props are literals, all optional; one per component. Not an import: a Tessera element that the shim pass owns ([ADR-152](../../decisions/ADR-152-navigator-route-transitions.md)) | a `Fragment` plus a mount effect `router.set_transition(effect, ms, easing, shared)`; the router service runs every push, pop and replace that changes the screen as a view transition |
| `Outlet` | supported | `<Outlet />` inside an element of a layout component that declares `children: Children`; the one prop is `context={ctx}` (see `useOutletContext`) | the layout's `{children}` slot (section 4.1) |
| `useOutletContext` | supported | `const ctx = useOutletContext<T>();` in a screen, with `<Outlet context={ctx} />` in the layout where `ctx` is a `const ctx: T = { ... };` of the layout body; `T` a scalar or a record of `bool`/`int`/`float`/`string`/`color`/`length` members (and optional members of any type) declared in the file that reads it or imported from the file that declares it | the layout's `<OutletContext_T.Provider value={...}>{children}</...>` and the screen's `useContext(OutletContext_T)` over one synthesized `createContext<T>(zero value)` per `T` (decision 11); a read under no provider sees the zero value; a consumer below an intermediate component receives the value through that intermediate's `set_forwarded_<Ctx>` setter and its sink registry (issue #1187 item 2), one hop per level |
| `useOutlet` | supported | `const outlet = useOutlet();` at the top of a layout component that declares `children: Children`, `outlet` read anywhere in the body or the returned JSX (issue #1186) | the binding is erased and each read is the layout's `children` slot, the same as `<Outlet />` |
| `useLocation` | supported | `const { pathname, search, hash } = useLocation();`, destructured, those three members only | `useService<RouterService>()` plus `useObservable(router.pathname)` per name |
| `useParams` | supported | `const { id, slug: s } = useParams();`, destructured; each name is a param the route's pattern declares (strings, as in react-router); an optional type argument, `useParams<"id" | "slug">()` or `useParams<{ id: string }>()`, names the params and every destructured name has to be one (ADR-116) | `useService<RouterService>()` plus `useObservable(router.param("id"))` per name, a keyed observable (section 4.3) |
| `Link` | supported | `to` as a static string path; `className`/`id`/`aria-*` pass through | `a href`, so an internal path goes through `LinkRouter` ([`html-aliases.md`](jsx-intrinsics-v1/html-aliases.md) section 3.5) |
| `NavLink` | supported | as `Link`, plus `end` (a flag or boolean literal), a string `className` and a one-expression `className={(state) => ...}` that reads only `state.isActive` | `a href` whose `className` is a conditional on the active expression over `useObservable(router.pathname)` (section 4.2) |
| `BrowserRouter`, `HashRouter`, `MemoryRouter`, `RouterProvider`, `createBrowserRouter` | unsupported | delete; the app root provides the controller | none |
| `useSearchParams` | supported | `const [searchParams, setSearchParams] = useSearchParams();` (the setter optional), optionally with a type argument `<{ page: int; q: string; open: bool }>` (typed reads) and/or a default object `({ page: 1, sort: "name" })` of literals; `searchParams.get("key")` and `searchParams.has("key")` with a literal key; `setSearchParams({ key: value })` with one to four keys and an optional second argument `{ replace: true|false }` (issues #1529 and #1530, ADR-105, ADR-116) | hoisted `useObservable(router.query("key"))` per distinct key (`router.query_int("key")` for an `int` key); `router.set_query("key", value)` or `set_query2`..`set_query4` (section 4.5) |
| `Navigate` | supported | `<Navigate to="/p" />`, `replace` a flag or boolean literal, no other attribute; `to` a string expression | `<TesseraNavigatePush to>` or `<TesseraNavigateReplace to>`, a synthesized component whose mount effect navigates (section 4.6) |
| `useLoaderData`, `useNavigation` | unsupported | `useResource`, `useTransition` (`pending-ui-v1.md`) | none |
| `useBlocker` | supported | `const blocker = useBlocker(dirty);`, the condition any expression, or a function `() => expr` that does not read its parameters; `blocker.state === "blocked"`, `blocker.proceed()`, `blocker.reset()` (issue #1528, ADR-105, ADR-116) | a keyed guard effect `router.set_block("Comp.blocker", when)` with cleanup `set_block("Comp.blocker", false)`, `useObservable(router.block_state)`, `router.proceed()`, `router.reset_block()` (section 4.4) |
| `Form`, `ScrollRestoration` | unsupported | the library `Form`; the restore snapshot | none |

`Link`/`NavLink` with a computed `to`, `replace`, `state`, `relative`, `reloadDocument`, `preventScrollReset`, `viewTransition` or `caseSensitive` is `TESSERA_SHIM_FORM`, as is a `NavLink` function `style`, a `className` function that reads anything but `state.isActive`, and `end` on a `Link`: the hint names `onClick={() => navigate(...)}` for a computed path. A destructured parameter (`({ isActive }) =>`) is not parsed in an arrow yet (#1119): write `(state) => state.isActive ? ...`.

`Route` outside `Routes`, `Routes` or `Route` holding anything but `Route`, `caseSensitive` and any attribute but `path`/`element`/`index`/`effect`, an `effect` that is not one of the literal names or sits on a pathless layout, a `.`/`..` path segment, a nested path outside its parent, `path="*"` (no catch-all), a missing or non-JSX `element`, an `index` route at the top, with a `path` or with children, a `Route` with neither `path`, `index` nor children, a layout whose `element` already has children, and `Routes` with an attribute other than `className`, or with a `className` that is not a static string, are `TESSERA_SHIM_FORM`. A `className` on a *spliced* `Routes` (a `Fragment` with no box to carry it) is also `TESSERA_SHIM_FORM`: it is accepted only where `Routes` becomes the wrapper `View` (the component root or an expression); wrap such a `Routes` in a `View` and put the class there. `Outlet` with a prop or children, as the root of a component, or in a component that does not declare `children: Children`, is `TESSERA_SHIM_FORM`.

`useParams` as a whole object (`const params = useParams();`), with an argument, with a type argument that is not string literals or a record of `string` members (`useParams<{ id: int }>()`: a param is a string, convert where it is used), a destructured name the type argument does not declare, and use inside a custom hook are `TESSERA_SHIM_FORM`.

`useLocation` as a whole object (`const location = useLocation();`), a member other than `pathname`/`search`/`hash` (`state`, `key`), an argument, and use inside a custom hook are `TESSERA_SHIM_FORM`. `search` and `hash` are always empty today: the route carries typed params, not a query or fragment.

`navigate(n)` with a number other than `-1` and `1`, a location object (`{ pathname }`), a state/relative/viewTransition
option, no argument and more than two arguments are `TESSERA_SHIM_FORM`. `useNavigate` with an
argument, as a destructuring or inside a custom hook is `TESSERA_SHIM_FORM`.

`useBlocker` with a function condition that reads its parameters (the locations have no form) or has a block body, no argument, a destructured result, the `blocker` object used as a value, `blocker.location`, and use inside a custom hook are `TESSERA_SHIM_FORM`. `useSearchParams` with a type argument that is not an object of `int`/`string`/`bool` members, a default that is not a literal of the declared type, a key the type or default does not declare, as an object destructuring, in a custom hook, `get` with a computed key, `getAll`/`toString`, a setter with an updater function, with five or more keys or with an option other than `{ replace }`, and the setter used as a value are `TESSERA_SHIM_FORM`. `Navigate` without `to`, with `state`/`relative`/`reloadDocument`, or with a computed `replace` is `TESSERA_SHIM_FORM`.

## 4. Lowering

```tsx
const navigate = useNavigate();
<Button onClick={() => navigate(`/orders/${id}`)} />
```

becomes, before the rules run, `const navigate = useService<RouterService>();` and
`navigate.push(...)`. The shim import is removed. From there the service rules of
[`services-manifest-v1.md`](services-manifest-v1.md) apply unchanged: the call is accepted in a handler
or an effect and is `TESSERA_REACT_SERVICE_CALL_IN_RENDER` while rendering. An effect's dependency list
loses `navigate`. Lowering adds the usual `ir::Component::services` entry (id `tessera.router`, type
`tessera::appfw::RouterService`, header `tessera/appfw/router_service.hpp`) and one `callService`
action; codegen emits the typed accessor and `static_assert` on the id.

A component holds one pointer per service interface, so the shim keeps one `useService<RouterService>()`
binding per component: `useNavigate`, `useLocation`, `useParams`, `Routes` and `NavLink` in one component share the
first and the others' uses are renamed to it (`shim_unify.cpp`). Before #1118 two of them in one component
lowered but were rejected by codegen ("declares service ... twice").

`RouterService` is built in: `useService<RouterService>()` resolves without a `ui/services.json` entry,
and a manifest entry named `RouterService` takes precedence.

### 4.1 `Routes` and `Route`: who owns the table

The app root owns the `RouteTable` and the `NavController`, one per window
([`navigation-v1.md`](navigation-v1.md) section 1; [`router-shim.md`](../design/router-shim.md)
decision 7). `<Routes>` does not declare it: a `<Route path>` names the table's pattern whose screen
it shows, written exactly as the table spells it (`/orders/:id`), and the lowered component shows the
`element` whose pattern equals `RouterService::pattern()`, the published pattern of the active
route. A path no table row has never matches, and a request for it is refused by the controller, not
by the compiler (the compiler does not see the C++ table). There is no catch-all.

Nested routes map onto flat table rows (the table is never nested): a child's full pattern is its
parent's pattern joined with its relative `path` (or its absolute `path`, which has to start with the
parent's), an `index` route is its parent's own pattern, and a pathless layout shares its parent's
pattern. A route with children is a layout: it lowers to `(p === "/a" || p === "/a/:id") && <Layout>
{children}</Layout>`, shown for its own pattern (when it has a `path`) and every pattern beneath it, and
each matching child is a bare conditional directly in the layout element's children (#1181; the layout's Slot may have conditional or list siblings, #1180; no wrapper element is emitted — the general bare-conditional slot form is closed by #1162, and a conditional component instance or a bare list in slot content is the same branch-slot shape). `<Outlet />` in the layout component lowers to its
`{children}` slot ([`jsx-subset-v1.md`](jsx-subset-v1.md) section on `Children`), so the layout is an
ordinary component with `children: Children`; a pattern no row names shows nothing in the slot.

**`lazy` route elements (ADR-121).** `lazy` is lazy initialization, never code loading: a route whose `element` is a
`lazy` component is built on its first show (`mount="lazy"`) as a commitment, and one that cannot be built late is a named
error (`TESSERA_LAZY_INELIGIBLE`, [`compiler-diagnostics-v1.md`](compiler-diagnostics-v1.md) section 3.4) with the
reason instead of a silent eager build. The rewrite lowers a route to `tesseraRoutePattern === "/p" && <X />`, so a
route element is an ordinary conditional branch and the same eligibility decides it; the route pattern itself needs
no lazy-specific code. A route whose `element` is a bare element (`<View>`, not a component) is a bare element
branch: `lazy` on it cannot defer anything and reports the same error. A layout with an `Outlet` slot stays eager;
only its leaf routes are lazy. A leaf route written directly in the layout's slot content is a slot-host
conditional branch of the route component, so an eligible one builds on its first show too (and at idle with
`mount="idle"`), attaching inside the layout's Slot parent; a slot-content branch inside a list item template
stays eager and reports the error. A lazy route the app
expects to open next may carry `mount="idle"` on its element
(`<Route path="/next" element={<Next mount="idle" />} />`): the same branch is pre-built from the owner's idle hook
while the scene is quiet (ADR-087 slice 6), so the first navigation is instant; `mount="eager"` on the element opts
out of late building. Per-route static data registration is not route-scoped yet (pending-ui-v1.md section 7).

A `className` on a non-spliced `Routes` (the component root, or an element in an expression) is kept on the wrapper `View` the rewrite emits, so the class reaches the DOM/class naming pass like any `View`'s (issue #1237). A spliced `Routes` (a direct child of an element) lowers to a `Fragment` with no box and refuses a `className` (section 3).

### 4.3 `useParams`: keyed observables

`RouterService::param(key)` is a *keyed* observable of the services manifest ([`services-manifest-v1.md`](services-manifest-v1.md)
`observables[].keyed`): TSX reads `useObservable(router.param("id"))` with a string-literal key, the
IR `observables` entry carries the `key`, and the generated base caches `&router->param("id")` at attach.
The value is the string of that param on the active route (empty when the active route has none),
republished at the frame boundary with the other location observables. A param is a string
because react-router's is; a typed read stays on the C++ side of the route.

### 4.2 `NavLink` active state

The match rule is react-router's, compared on the published pathname (`RouterService::pathname()`):
`to` is active when the pathname equals it (a trailing slash on `to` is ignored) or, unless `end`,
continues it at a `/` boundary; `to="/"` without `end` is active on every path, as in react-router.
The rule is folded at compile time into an expression, so there is no run-time matcher. A plain
`NavLink` gets the class `active` while active (appended to a string `className`), as in
react-router, and `aria-current` is `"page"` while active and `"false"` otherwise unless the author
wrote one (a closed-set V1 name; the accessibility tree sets `State::Current`).
The state is read as `(state) => state.isActive` or destructured, `({ isActive }) =>` or
`({ isActive: on }) =>`; a destructured parameter is accepted only as an attribute value and only
the NavLink shim consumes it (another member, or a non-NavLink element, is `TESSERA_SHIM_FORM`).


### 4.4 `useBlocker`: a guard effect (issue #1528, ADR-105)

```tsx
const blocker = useBlocker(dirty);
{blocker.state === "blocked" && <Dialog onYes={() => blocker.proceed()} onNo={() => blocker.reset()} />}
```

becomes `useEffect(() => { router.set_block("Nav.blocker", dirty); return () => { router.set_block("Nav.blocker", false); }; }, [dirty]);`, so the
controller holds a navigation while the condition is true and releases it when it turns false or the screen
unmounts. The holds are **keyed** (ADR-116): each blocker sets and clears a flag named `Component.binding`, so two blockers (two forms on one screen, a layout and a page) do not release each other (an effect cleanup runs with the current render's values, so a counter it decrements could not know whether the previous run held); `router.block(bool)` stays as the single manual flag and the controller blocks while that flag or any key is set. Two live instances of one component share their keys. The condition may be any expression, or a function `() => expr` that does not read its parameters (the locations react-router passes have no form); the effect depends on every name the condition reads. `blocker.state` reads the string observable `router.block_state` (`"blocked"` while a request is held,
else `"unblocked"`; react-router's `"proceeding"` does not exist because the controller applies at once);
`blocker.proceed()` replays the held request and `blocker.reset()` drops it. Held are `navigate(to)`,
`navigate(to, { replace })` and `navigate(-1)`, a pop, and the system Back (consumed, so the host does not also
exit). The close-the-window half (the `beforeunload` equivalent) is a lifecycle vote: `NavRouterService` is itself an
`AppLifecycleObserver` whose `on_terminate_requested` answers `Defer` while a blocker is active, so the app owner
attaches it once, `app.attach_observer(RouterService::kServiceId, router)`, and `Application::request_termination()`
reports `Deferred` while a form is dirty, with nothing more in the TSX (`NavUnloadGuard` stays for an owner that
holds a bare controller). A held request is dropped when the guard is released.

### 4.5 `useSearchParams`: keyed query observables (issue #1529, ADR-105)

`searchParams.get("page")` becomes the hoisted constant `useObservable(router.query("page"))`, one per distinct
literal key (the same keyed shape as `useParams`, section 4.3), so a read follows the active location at the frame
boundary. An absent key reads as `""`, not `null`. `setSearchParams({ page: next })` becomes
`router.set_query("page", next)`: it edits the active entry's query **in place**, so history does not grow, and it
**merges** (keys not named are kept, an empty string removes a key) where react-router replaces the whole query.
`useLocation().search` now carries the encoded query (`?page=2&q=a%20b`). Native keeps the query in memory on
the entry; the web target's URL sync is the host's and is not part of this slice. Bounds: 32 keys, 2048 bytes
per key or value (a longer one is refused, `last_error()` is `CapacityExceeded`).

**Typed keys and defaults (ADR-116).** `useSearchParams<{ page: int; q: string; open: bool }>()` declares the keys:
`get("page")` is then an `int` (the keyed observable `router.query_int("page")`, 0 when absent or not a decimal
number that fits), `get("q")` a `string`, `get("open")` a `bool` (`"true"` or `"1"`), and a key outside the type is
`TESSERA_SHIM_FORM`. A default object, `useSearchParams({ page: 1, sort: "name" })` (literals, alone or with the type
argument; the types are then inferred), makes an absent key read its default: `get("page")` is
`raw === "" ? 1 : int`. Writes convert back: an `int` value is written as its decimal text, a `bool` as `"true"` or
removed. `searchParams.has("q")` is `get("q") !== ""` (an empty value and an absent key are the same here).
`setSearchParams({ a, b })` with two to four keys is one `set_query2`..`set_query4` call (a service call has no
variadic form); more keys are `TESSERA_SHIM_FORM`. The optional second argument `{ replace: true|false }` is
accepted and ignored: the edit is always in place (decision b of ADR-105).

### 4.6 `<Navigate>`: navigate on mount (issue #1529, ADR-105)

`<Navigate to="/login" replace />` becomes `<TesseraNavigateReplace to="/login" />` (no `replace`:
`TesseraNavigatePush`), a component the shim adds to the module on first use, whose body is
`useEffect(() => { router.replace(to); }, [to]);` over a box-less `View`. The effect runs when the element
mounts, which is what react-router's element does, so `{!user && <Navigate to="/login" replace />}` redirects
exactly when the condition first holds.

## 5. Runtime semantics

| Method | Controller call | Notes |
|---|---|---|
| `push(path)` | `NavController::push` | route match, typed params and the route's duplicate policy apply |
| `replace(path)` | `NavController::replace` | history does not grow |
| `back()` | `NavController::back` | modal/sheet first, then pop; at root is reported, not an error |
| `forward()` | `NavController::forward` | re-enters what back left; nothing to go to is not an error |
| `param(key)` | none (read) | the keyed string observable of one route param, created on first use (at attach, never in a frame), stable for the service's life, republished with the location; empty when the active route lacks the key |
| `pathname()`, `search()`, `hash()` | none (read) | scalar `Observable<std::string>` for `useLocation`, republished at the frame boundary from `NavController::route()`; the path is rebuilt from the route pattern and its params (percent-encoded), `NavRouterService` takes the window's scheduler |
| `set_block(key, when)` | `set_blocking` | the keyed hold a blocker lowers to (ADR-116): sets or clears the flag `key`, the controller blocks while `block(true)` or any key is set; `NavRouterService` is also the unload guard (`on_terminate_requested` defers while blocking) |
| `block(when)`, `proceed()`, `reset_block()` | `set_blocking`, `proceed`, `reset_block` | the blocker of ADR-105: a held push/replace/pop_to/back answers `Blocked` (`last_error()`), `proceed` with nothing held is `NothingHeld` |
| `block_state()` | none (read) | string observable, `"blocked"` while a request is held (`RouteSnapshot::blocked`), republished at the frame boundary |
| `set_query2`, `set_query3`, `set_query4`, `query_int(key)` | `set_query` per pair | several keys in one call (every pair applied in order, `last_error()` is the first refusal) and the integer read of a key (ADR-116) |
| `set_query(key, value)`, `query(key)` | `set_query` | the entry's query edited in place and one keyed string observable per key (section 4.5); `search()` is the encoded query |
| `last_error()` | none | the last refusal (`NotFound`, an invalid param, `CapacityExceeded`), cleared by the next accepted request |

Requests commit at the frame boundary, like every controller request. Deep links and restore are
controller features; the service navigates on the stack they produce.

## 6. Tests

- `tests/unit/appfw_router_service_tests.cpp`: route match with params, a refused path recorded and the
  stack untouched, replace keeps depth, back, a cold deep link then back and push.
- `tests/unit/shim_router_tests.cpp`: every supported form lowers to the expected `callService` action
  and requirement (no manifest), an alias and the `react-router` specifier, the evaluator reaches the
  sink, each rejected `navigate`/`useNavigate` form, and one diagnostic per table status with its hint.
- `tests/unit/appfw_router_service_tests.cpp` also covers the location observables (frame-boundary publish, one notification per frame, optional and encoded params, a cold deep link).
- `tests/unit/shim_router_tests.cpp` also covers `Routes`/`Route` (one pattern-observable read, each rejected form) and the `NavLink` active state (one pathname read shared by several links, each rejected form), and
  `tests/unit/appfw_router_service_tests.cpp` the `pattern()` observable. It also covers `useLocation` (observable reads of the built-in service, rename, coexistence with `useNavigate`, each rejected form) and `Link`/`NavLink`: the `href` and Tab stop on the lowered node, an alias, and each rejected attribute.
- `tests/unit/shim_router_nested_tests.cpp`: `useParams` (keyed reads, rename, each rejected form, a keyed accessor read without its key), nested/index/pathless routes and `Outlet` (each matching branch a bare conditional directly in the layout's slot, issue #1162), each rejected nested form; `tests/unit/appfw_router_service_tests.cpp` also covers `param(key)`.
- `tests/unit/codegen_router_shim_runtime_tests.cpp`: Routes, nested/index `Route`, `Outlet`, `NavLink`, `useLocation` and `useParams` compiled to C++ and driven over a real `NavRouterService` (`codegen_router_shim_emit` is the build-time front-end tool); the outlet context is also read below one and two intermediates (`Wrapper`, `DeepWrapper`/`DetailLabel`, issue #1187 item 2).
- `tests/unit/appfw_navigation_guard_tests.cpp`: the blocker (held push, replace, pop_to and back, proceed, reset, latest wins, unguarded requests, release drops the held request, the `blocked` snapshot at the frame boundary), the service surface, the unload guard's terminate vote, and the query (parsed from a pushed path, `set_query` in place and bounded, duplicate policy); `tests/unit/shim_router_guards_tests.cpp`: `useBlocker`, `useSearchParams` and `Navigate` lowering and every rejected form; `codegen_router_shim_runtime_tests` also drives a Guard screen and a Redirect from TSX over a real controller, and (ADR-116) two keyed blockers releasing one at a time (`Dual`) and a typed and a defaulted query (`Filters`, `Paged`) clicked and read back over it.
- `tests/unit/jsx_diagnostics_cases.hpp`: a fixture per `TESSERA_SHIM_*` code and the golden.

## 7. Versioning

The package version follows [`package-manifest-v1.md`](package-manifest-v1.md). Adding a supported name is additive; removing a supported name or changing its lowering is a new spec
version.