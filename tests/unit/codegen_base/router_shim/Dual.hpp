// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Dual` screen of the `codegen_router_shim` fixture (ADR-105,
// ADR-116). The TSX has no `bind::` member, so the class only exists to be the `Self` the generated
// base is instantiated with.

#pragma once

#include "Dual.g.hpp"

namespace demo {

class Dual final : public gen::DualBase<Dual> {
private:
    friend struct gen::DualBase<Dual>;
};

} // namespace demo