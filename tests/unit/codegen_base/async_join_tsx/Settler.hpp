// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_join_tsx` fixture (ADR-124 slice 6): the TSX has only
// inline handlers, so the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Settler.g.hpp"

namespace demo {

class Settler final : public gen::SettlerBase<Settler> {
private:
    friend struct gen::SettlerBase<Settler>;
};

} // namespace demo
