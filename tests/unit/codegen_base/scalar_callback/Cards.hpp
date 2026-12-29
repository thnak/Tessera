// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Cards` component of the `codegen_scalar_callback` fixture:
// the parent that omits one card's record and passes another's.

#pragma once

#include "Cards.g.hpp"

namespace scalar_callback {

class Cards final : public gen::CardsBase<Cards> {
private:
    friend struct gen::CardsBase<Cards>;
};

} // namespace scalar_callback
