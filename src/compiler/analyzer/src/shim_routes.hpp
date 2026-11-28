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
//         with  const tesseraRoutesService = useService<RouterService>();
//               const tesseraRoutePattern = useObservable(tesseraRoutesService.pattern);
//
// The route table stays data in the app root (navigation-v1.md section 1): a `<Route path>` is not
// a declaration, it names the table's pattern whose screen it shows, compared with the published
// pattern of the active route.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::jsx::shim {

inline constexpr std::string_view kRoutesService = "tesseraRoutesService";
inline constexpr std::string_view kRoutePattern = "tesseraRoutePattern";

struct RouteLocals {
    std::string routes; // the local name of the `Routes` import, empty when not imported
    std::string route;  // the local name of the `Route` import
};

void rewrite_routes(Module& module, DiagnosticSink& sink, const RouteLocals& locals);

} // namespace tessera::compiler::jsx::shim
