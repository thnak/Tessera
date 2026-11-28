## Summary

- Decision recorded (docs/design/router-shim.md decisions 7 and 8): the app root keeps owning the `RouteTable` and the `NavController`; `<Routes>` selects, it does not declare. A `<Route path>` names a table pattern.
- `Routes`/`Route` lower to pattern-guarded children over a new `RouterService::pattern()` observable (a Fragment, or a View when Routes is the root).
- `NavLink` active state: react-router's match rule folded at compile time over the `pathname` observable; `end`, a string className (gets `active`) and `(state) => state.isActive ? a : b`.
- Shared AST builders extracted to `shim_ast_build.hpp`; `useLocation` rewrite reuses them.
- Spec, design note, typings and coverage table updated. Refs #1109; remainder split into #1118 (Outlet, nested routes, useParams, runtime test) and #1119 (destructured arrow params, aria-current).

## Verification

- Linux GCC 15 -Werror: shim_router, shim_store, shim_i18n, appfw_router_service, jsx_diagnostics_registry, jsx_module pass.
- gates.py --quiet 15/15; clang-format 22.1.3 on changed C++.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
