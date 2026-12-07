# Router shim v1 (`react-router-dom` subset)

Status: draft, implemented (issue #549, ADR-058 section 5 step 3; nested routes, `Outlet` and `useParams`, issue #1118). Rationale:
[`design/router-shim.md`](../design/router-shim.md). Terms: **shim** and **coverage table** as in the
design note; **pending** is a covered name whose lowering has not landed.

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

One row per exported name: **Name**, **Status** (`supported`, `pending`, `unsupported`), **Form** (the
accepted spelling), **Lowering** (what it becomes). A name absent from the table is
`TESSERA_SHIM_UNSUPPORTED`. The table's data lives in `src/compiler/analyzer/src/shim_table.cpp`; this
spec and that file are the same facts and the shim tests name every row.

| Code | When | The message always carries |
|---|---|---|
| `TESSERA_SHIM_UNSUPPORTED` | an imported name that is outside the table or has status `unsupported` | the replacement or the section to read |
| `TESSERA_SHIM_FORM` | a supported name written in a form outside the table | the accepted form |
| `TESSERA_SHIM_PENDING` | an imported name with status `pending` | the form to write until it lands, and the issue |

## 3. Coverage table

| Name | Status | Form | Lowering |
|---|---|---|---|
| `useNavigate` | supported | `const navigate = useNavigate();` at the top of a component | `useService<RouterService>()` |
| `navigate(to)` | supported | one expression argument, a path string | `navigate.push(to)` |
| `navigate(to, { replace })` | supported | `replace` as a boolean literal, no other option | `.replace(to)` or `.push(to)` |
| `navigate(-1)` | supported | exactly `-1`, no options | `navigate.back()` |
| `Routes`, `Route` | supported | `<Routes>` holding `<Route path="/p" element={<X />} />`, `path` a static pattern of the app root's `RouteTable` (relative or absolute; a relative one resolves against the parent route, and at the top against `/`; absolute-under-parent when nested), `element` a JSX element; `<Route index element>` and `<Route path element>` with nested `Route` children (a layout, `path` optional); a `className` static string on a non-spliced `Routes` (issue #1237) | a `Fragment` (a `View` when `Routes` is the root or sits in an expression) of `tesseraRoutePattern === "/p" && <X />` children over `useObservable(router.pattern)`; the `className` is the wrapper `View`'s class; a layout shows for every pattern beneath it and receives the matching child as its children (section 4.1) |
| `Outlet` | supported | `<Outlet />` inside an element of a layout component that declares `children: Children`; the one prop is `context={ctx}` (see `useOutletContext`) | the layout's `{children}` slot (section 4.1) |
| `useOutletContext` | supported | `const ctx = useOutletContext<T>();` in a screen, with `<Outlet context={ctx} />` in the layout where `ctx` is a `const ctx: T = { ... };` of the layout body; `T` a scalar or a record of `bool`/`int`/`float`/`string`/`color`/`length` members (and optional members of any type) declared in the file that reads it | the layout's `<OutletContext_T.Provider value={...}>{children}</...>` and the screen's `useContext(OutletContext_T)` over one synthesized `createContext<T>(zero value)` per `T` (decision 11); a read under no provider sees the zero value |
| `useOutlet` | supported | `const outlet = useOutlet();` at the top of a layout component that declares `children: Children`, `outlet` read anywhere in the body or the returned JSX (issue #1186) | the binding is erased and each read is the layout's `children` slot, the same as `<Outlet />` |
| `useLocation` | supported | `const { pathname, search, hash } = useLocation();`, destructured, those three members only | `useService<RouterService>()` plus `useObservable(router.pathname)` per name |
| `useParams` | supported | `const { id, slug: s } = useParams();`, destructured; each name is a param the route's pattern declares (strings, as in react-router) | `useService<RouterService>()` plus `useObservable(router.param("id"))` per name, a keyed observable (section 4.3) |
| `Link` | supported | `to` as a static string path; `className`/`id`/`aria-*` pass through | `a href`, so an internal path goes through `LinkRouter` ([`html-aliases.md`](jsx-intrinsics-v1/html-aliases.md) section 3.5) |
| `NavLink` | supported | as `Link`, plus `end` (a flag or boolean literal), a string `className` and a one-expression `className={(state) => ...}` that reads only `state.isActive` | `a href` whose `className` is a conditional on the active expression over `useObservable(router.pathname)` (section 4.2) |
| `BrowserRouter`, `HashRouter`, `MemoryRouter`, `RouterProvider`, `createBrowserRouter` | unsupported | delete; the app root provides the controller | none |
| `useSearchParams` | unsupported | a typed route param (`navigation-v1.md` section 1) | none |
| `Navigate` | unsupported | `navigate(path, { replace: true })` from an effect or handler | none |
| `useLoaderData`, `useNavigation` | unsupported | `useResource`, `useTransition` (`pending-ui-v1.md`) | none |
| `useBlocker` | unsupported | a guard on the controller (`navigation-v1.md` section 4) | none |
| `Form`, `ScrollRestoration` | unsupported | the library `Form`; the restore snapshot | none |

`Link`/`NavLink` with a computed `to`, `replace`, `state`, `relative`, `reloadDocument`, `preventScrollReset`, `viewTransition` or `caseSensitive` is `TESSERA_SHIM_FORM`, as is a `NavLink` function `style`, a `className` function that reads anything but `state.isActive`, and `end` on a `Link`: the hint names `onClick={() => navigate(...)}` for a computed path. A destructured parameter (`({ isActive }) =>`) is not parsed in an arrow yet (#1119): write `(state) => state.isActive ? ...`.

`Route` outside `Routes`, `Routes` or `Route` holding anything but `Route`, `caseSensitive` and any attribute but `path`/`element`/`index`, a `.`/`..` path segment, a nested path outside its parent, `path="*"` (no catch-all), a missing or non-JSX `element`, an `index` route at the top, with a `path` or with children, a `Route` with neither `path`, `index` nor children, a layout whose `element` already has children, and `Routes` with an attribute other than `className`, or with a `className` that is not a static string, are `TESSERA_SHIM_FORM`. A `className` on a *spliced* `Routes` (a `Fragment` with no box to carry it) is also `TESSERA_SHIM_FORM`: it is accepted only where `Routes` becomes the wrapper `View` (the component root or an expression); wrap such a `Routes` in a `View` and put the class there. `Outlet` with a prop or children, as the root of a component, or in a component that does not declare `children: Children`, is `TESSERA_SHIM_FORM`.

`useParams` as a whole object (`const params = useParams();`), with an argument or type argument, and use inside a custom hook are `TESSERA_SHIM_FORM`.

`useLocation` as a whole object (`const location = useLocation();`), a member other than `pathname`/`search`/`hash` (`state`, `key`), an argument, and use inside a custom hook are `TESSERA_SHIM_FORM`. `search` and `hash` are always empty today: the route carries typed params, not a query or fragment.

`navigate(n)` with another number, a location object (`{ pathname }`), a state/relative/viewTransition
option, no argument and more than two arguments are `TESSERA_SHIM_FORM`. `useNavigate` with an
argument, as a destructuring or inside a custom hook is `TESSERA_SHIM_FORM`.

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
each matching child is a bare conditional directly in the layout element's children (#1181; the layout's Slot may have conditional or list siblings, #1180). `<Outlet />` in the layout component lowers to its
`{children}` slot ([`jsx-subset-v1.md`](jsx-subset-v1.md) section on `Children`), so the layout is an
ordinary component with `children: Children`; a pattern no row names shows nothing in the slot.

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
react-router; `aria-current` is not set (it is not a V1 `aria-*` name yet, follow-up).
The state is read as `(state) => state.isActive` or destructured, `({ isActive }) =>` or
`({ isActive: on }) =>`; a destructured parameter is accepted only as an attribute value and only
the NavLink shim consumes it (another member, or a non-NavLink element, is `TESSERA_SHIM_FORM`).

## 5. Runtime semantics

| Method | Controller call | Notes |
|---|---|---|
| `push(path)` | `NavController::push` | route match, typed params and the route's duplicate policy apply |
| `replace(path)` | `NavController::replace` | history does not grow |
| `back()` | `NavController::back` | modal/sheet first, then pop; at root is reported, not an error |
| `param(key)` | none (read) | the keyed string observable of one route param, created on first use (at attach, never in a frame), stable for the service's life, republished with the location; empty when the active route lacks the key |
| `pathname()`, `search()`, `hash()` | none (read) | scalar `Observable<std::string>` for `useLocation`, republished at the frame boundary from `NavController::route()`; the path is rebuilt from the route pattern and its params (percent-encoded), `NavRouterService` takes the window's scheduler |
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
- `tests/unit/shim_router_nested_tests.cpp`: `useParams` (keyed reads, rename, each rejected form, a keyed accessor read without its key), nested/index/pathless routes and `Outlet`, each rejected nested form; `tests/unit/appfw_router_service_tests.cpp` also covers `param(key)`.
- `tests/unit/codegen_router_shim_runtime_tests.cpp`: Routes, nested/index `Route`, `Outlet`, `NavLink`, `useLocation` and `useParams` compiled to C++ and driven over a real `NavRouterService` (`codegen_router_shim_emit` is the build-time front-end tool).
- `tests/unit/jsx_diagnostics_cases.hpp`: a fixture per `TESSERA_SHIM_*` code and the golden.

## 7. Versioning

The package version follows [`package-manifest-v1.md`](package-manifest-v1.md). Moving a name from
pending to supported is additive; removing a supported name or changing its lowering is a new spec
version.
