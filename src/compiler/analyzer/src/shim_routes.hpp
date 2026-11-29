// SPDX-License-Identifier: MIT

// The `<Routes>`/`<Route>` rewrite of the shim pass (docs/specs/router-shim-v1.md section 4.1,
// docs/design/router-shim.md decision 7), kept out of shim_expansion.cpp so each file stays one
// responsibility.
//
//   <Routes>
//     <Route path="/" element={<Home />} />
//     <Route path="/orders/:id" element={<Order />} />
//   </Routes>
//     ->  <>
//           {tesseraRoutePattern === "/" && <Home />}
//           {tesseraRoutePattern === "/orders/:id" && <Order />}
//         </>
//
// Nested routes (issue #1118) map to flat table rows: a child path joins its parent's pattern, an
// index route is its parent's pattern, and a layout route shows its element (with the matching
// child as the element's children, the `<Outlet />` slot) for every pattern beneath it:
//   <Route path="/orders" element={<Layout />}>
//     <Route index element={<List />} />  <Route path=":id" element={<Order />} />
//   </Route>
//     ->  {(p === "/orders" || p === "/orders/:id") && <Layout><View>
//           {p === "/orders" && <List />}{p === "/orders/:id" && <Order />}</View></Layout>}
//         with  const tesseraRoutesService = useService<RouterService>();
//               const tesseraRoutePattern = useObservable(tesseraRoutesService.pattern);
//
// The route table stays data in the app root (navigation-v1.md section 1): a `<Route path>` is not
// a declaration, it names the table's pattern whose screen it shows, compared with the published
// pattern of the active route.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <set>
#include <string>
#include <string_view>

namespace tessera::compiler::jsx::shim {

inline constexpr std::string_view kRoutesService = "tesseraRoutesService";
inline constexpr std::string_view kRoutePattern = "tesseraRoutePattern";

struct RouteLocals {
    std::string routes; // the local name of the `Routes` import, empty when not imported
    std::string route;  // the local name of the `Route` import
};

// `<Outlet />` of a layout component -> its `{children}` slot (issue #1118).
// An `<Outlet context={ctx} />` also records its value type in `context_types` (decision 11).
void rewrite_outlets(Module& module, DiagnosticSink& sink, const std::string& outlet,
                     std::set<std::string>& context_types);

void rewrite_routes(Module& module, DiagnosticSink& sink, const RouteLocals& locals);

} // namespace tessera::compiler::jsx::shim
