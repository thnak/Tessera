// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Plain` layout of the `codegen_router_shim` fixture (issue #1181): a
// plain `<Outlet />` whose matching route is a bare conditional in the slot. The TSX has no
// `bind::` member, so the class only exists to be the `Self` the generated base is instantiated
// with.

#pragma once

#include "Plain.g.hpp"

namespace demo {

class Plain final : public gen::PlainBase<Plain> {
private:
    friend struct gen::PlainBase<Plain>;
};

} // namespace demo
