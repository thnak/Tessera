// SPDX-License-Identifier: MIT

// The active state of `NavLink` (docs/specs/router-shim-v1.md section 4.2), kept out of
// shim_expansion.cpp so each file stays one responsibility.
//
//   <NavLink to="/orders" end className={(s) => s.isActive ? "on" : "off"}>x</NavLink>
//     ->  <a href="/orders" className={tesseraNavPath === "/orders" ? "on" : "off"}>x</a>
//         with  const tesseraNavService = useService<RouterService>();
//               const tesseraNavPath = useObservable(tesseraNavService.pathname);
//
// The match rule is react-router's: `to` is active when the pathname equals it or, unless `end`,
// continues it under a `/` segment boundary (`to="/"` without `end` matches every path). It is
// decided at compile time into an expression over the pathname observable, so the active state
// repaints through the ordinary observable machinery and needs no run-time matcher.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::jsx::shim {

inline constexpr std::string_view kNavService = "tesseraNavService";
inline constexpr std::string_view kNavPath = "tesseraNavPath";

// Rewrites the active-state attributes of a `NavLink` element whose `to` is the static path
// `to`: removes `end`, and replaces or adds `className` with the conditional above. Reports
// `TESSERA_SHIM_FORM` and returns false for a form outside the table (a style function, a
// `className` function that reads anything but `isActive`).
[[nodiscard]] bool rewrite_navlink_state(JsxNode& node, DiagnosticSink& sink,
                                         const std::string& to);

// The two statements a component that holds such a link starts with.
[[nodiscard]] std::vector<Statement> navlink_bindings(const Span& span);

} // namespace tessera::compiler::jsx::shim
