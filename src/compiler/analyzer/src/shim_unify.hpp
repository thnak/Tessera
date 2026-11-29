// SPDX-License-Identifier: MIT

// One router binding per component (issue #1118). The shim rewrites each of `useNavigate`,
// `useLocation`, `useParams`, `Routes` and `NavLink` to its own
// `const <name> = useService<RouterService>();`, but a generated component holds one pointer per
// service interface, so a component that uses two of them would be rejected by codegen
// ("declares service ... twice"). This pass keeps the first binding of each component and renames
// the others' uses to it, so every shim composes in one component.
#pragma once

#include "tessera/compiler/jsx/module_ast.hpp"

namespace tessera::compiler::jsx::shim {

void unify_router_bindings(Module& module);

} // namespace tessera::compiler::jsx::shim
