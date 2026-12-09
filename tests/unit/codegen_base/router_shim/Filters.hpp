// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Filters` screen of the `codegen_router_shim` fixture (ADR-105,
// ADR-116). The TSX has no `bind::` member, so the class only exists to be the `Self` the generated
// base is instantiated with.

#pragma once

#include "Filters.g.hpp"

namespace demo {

class Filters final : public gen::FiltersBase<Filters> {
private:
    friend struct gen::FiltersBase<Filters>;
};

} // namespace demo