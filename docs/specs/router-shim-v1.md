# Router shim v1 (`react-router-dom` subset)

Status: draft, first slice implemented (issue #549, ADR-058 section 5 step 3). Rationale:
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
| `Routes`, `Route` | supported | `<Routes>` holding only `<Route path="/p" element={<X />} />`, `path` a static absolute pattern of the app root's `RouteTable`, `element` a JSX element | a `Fragment` (a `View` when `Routes` is the root or sits in an expression) of `tesseraRoutePattern === "/p" && <X />` children over `useObservable(router.pattern)` (section 4.1) |
| `Outlet` | pending (#1118) | declare each screen as its own absolute `<Route path>` | nested routes and a layout slot |
| `useLocation` | supported | `const { pathname, search, hash } = useLocation();`, destructured, those three members only | `useService<RouterService>()` plus `useObservable(router.pathname)` per name |
| `useParams` | pending (#1118) | read a typed route param on the C++ side of the route | a per-route typed record needs a keyed observable the service manifest cannot express yet |
| `Link` | supported | `to` as a static string path; `className`/`id`/`aria-*` pass through | `a href`, so an internal path goes through `LinkRouter` ([`html-aliases.md`](jsx-intrinsics-v1/html-aliases.md) section 3.5) |
| `NavLink` | supported | as `Link`, plus `end` (a flag or boolean literal), a string `className` and a one-expression `className={(state) => ...}` that reads only `state.isActive` | `a href` whose `className` is a conditional on the active expression over `useObservable(router.pathname)` (section 4.2) |
| `BrowserRouter`, `HashRouter`, `MemoryRouter`, `RouterProvider`, `createBrowserRouter` | unsupported | delete; the app root provides the controller | none |
| `useSearchParams` | unsupported | a typed route param (`navigation-v1.md` section 1) | none |
| `Navigate` | unsupported | `navigate(path, { replace: true })` from an effect or handler | none |
| `useLoaderData`, `useNavigation` | unsupported | `useResource`, `useTransition` (`pending-ui-v1.md`) | none |
| `useBlocker` | unsupported | a guard on the controller (`navigation-v1.md` section 4) | none |
| `Form`, `ScrollRestoration` | unsupported | the library `Form`; the restore snapshot | none |

`Link`/`NavLink` with a computed `to`, `replace`, `state`, `relative`, `reloadDocument`, `preventScrollReset`, `viewTransition` or `caseSensitive` is `TESSERA_SHIM_FORM`, as is a `NavLink` function `style`, a `className` function that reads anything but `state.isActive`, and `end` on a `Link`: the hint names `onClick={() => navigate(...)}` for a computed path. A destructured parameter (`({ isActive }) =>`) is not parsed in an arrow yet (#1119): write `(state) => state.isActive ? ...`.

`Route` outside `Routes`, `Routes` holding anything but `Route`, `Route` with `index`, `caseSensitive`, children (a nested route), a relative path, `path="*"`, a missing or non-JSX `element`, and `Routes` with an attribute are `TESSERA_SHIM_FORM`.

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

`RouterService` is built in: `useService<RouterService>()` resolves without a `ui/services.json` entry,
and a manifest entry named `RouterService` takes precedence.

### 4.1 `Routes` and `Route`: who owns the table

The app root owns the `RouteTable` and the `NavController`, one per window
([`navigation-v1.md`](navigation-v1.md) section 1; [`router-shim.md`](../design/router-shim.md)
decision 7). `<Routes>` does not declare it: a `<Route path>` names the table's pattern whose screen
it shows, written exactly as the table spells it (`/orders/:id`), and the lowered component shows the
`element` whose pattern equals `RouterService::pattern()`, the published pattern of the active
route. A path no table row has never matches, and a request for it is refused by the controller, not
by the compiler (the compiler does not see the C++ table). There is no catch-all and no nested
route (`Outlet` is pending): every screen is its own absolute `<Route>`.

### 4.2 `NavLink` active state

The match rule is react-router's, compared on the published pathname (`RouterService::pathname()`):
`to` is active when the pathname equals it (a trailing slash on `to` is ignored) or, unless `end`,
continues it at a `/` boundary; `to="/"` without `end` is active on every path, as in react-router.
The rule is folded at compile time into an expression, so there is no run-time matcher. A plain
`NavLink` gets the class `active` while active (appended to a string `className`), as in
react-router, and `aria-current="page"` (`"false"` otherwise) unless the element writes its own.
The state is read as `(state) => state.isActive` or destructured, `({ isActive }) =>` or
`({ isActive: on }) =>`; a destructured parameter is accepted only as an attribute value and only
the NavLink shim consumes it (another member, or a non-NavLink element, is `TESSERA_SHIM_FORM`).

## 5. Runtime semantics

| Method | Controller call | Notes |
|---|---|---|
| `push(path)` | `NavController::push` | route match, typed params and the route's duplicate policy apply |
| `replace(path)` | `NavController::replace` | history does not grow |
| `back()` | `NavController::back` | modal/sheet first, then pop; at root is reported, not an error |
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
- `tests/unit/jsx_diagnostics_cases.hpp`: a fixture per `TESSERA_SHIM_*` code and the golden.

## 7. Versioning

The package version follows [`package-manifest-v1.md`](package-manifest-v1.md). Moving a name from
pending to supported is additive; removing a supported name or changing its lowering is a new spec
version.
