## Summary

Closes #1118. Outlet, nested/index routes, useParams, and a generated-C++ runtime test of the react-router shim.

- **useParams** as a keyed observable: the services manifest gains an additive `observables[].keyed` (accessor takes a literal string key); the IR `observables` entry gets an optional `key`; codegen caches `router->param("id")` at attach. `RouterService::param(key)` / `NavRouterService` own one string observable per key, updated at the frame boundary. `const { id } = useParams()` lowers to one keyed read per name. No new manifest or IR version (both additive).
- **Nested/index routes and Outlet**: the table stays flat; a nested `Route` is a view over rows (child path joined to the parent, index = parent pattern, pathless layouts). A route with children is a layout shown for every pattern beneath it; `<Outlet />` is the layout component's `{children}` slot, with the matching child inside one `View`.
- **Bug found by the runtime test**: two shim hooks in one component (e.g. useNavigate + useLocation) lowered but codegen rejected two RouterService bindings. New `shim_unify.cpp` keeps one binding per component.
- **Runtime test** `codegen_router_shim_runtime`: Routes, nested layout, index route, Outlet, NavLink active class, useLocation and useParams compiled through the real front end and driven over a real NavRouterService/NavController (subscriptions, one-update-per-frame, unmount).
- Test fixture split: shared `shim_router_test_support.hpp` so shim_router_tests.cpp stays under the size limit.
- Follow-up filed: #1136 (useOutletContext, relative top-level paths, bare-conditional slot content).

## Verification

- Linux (thnak-server, GCC 15, Debug): shim_router, shim_router_nested, services_manifest, appfw_router_service, codegen_router_shim_runtime, plus the observable, services, ir, shim_store/i18n and codegen tsx suites (see the final report for the exact list).
- Windows vs2026 Release: shim_router, shim_router_nested, services_manifest, appfw_router_service, codegen_router_shim_runtime pass.
- `python -B scripts/gates.py --quiet`: 15/15. clang-format 22.1.3 clean.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
