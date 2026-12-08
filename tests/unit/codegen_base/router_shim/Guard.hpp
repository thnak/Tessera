// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Guard` screen of the `codegen_router_shim` fixture (ADR-105): a
// `useBlocker` and `useSearchParams` form. The TSX has no `bind::` member, so the class only exists
// to be the `Self` the generated base is instantiated with.

#pragma once

#include "Guard.g.hpp"

namespace demo {

class Guard final : public gen::GuardBase<Guard> {
private:
    friend struct gen::GuardBase<Guard>;
};

} // namespace demo
