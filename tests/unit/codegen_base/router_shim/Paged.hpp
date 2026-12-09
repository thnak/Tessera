// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Paged` screen of the `codegen_router_shim` fixture (ADR-105,
// ADR-116). The TSX has no `bind::` member, so the class only exists to be the `Self` the generated
// base is instantiated with.

#pragma once

#include "Paged.g.hpp"

namespace demo {

class Paged final : public gen::PagedBase<Paged> {
private:
    friend struct gen::PagedBase<Paged>;
};

} // namespace demo