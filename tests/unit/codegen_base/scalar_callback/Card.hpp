// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Card` component of the `codegen_scalar_callback` fixture:
// the card with an omittable record prop.

#pragma once

#include "Card.g.hpp"

namespace scalar_callback {

class Card final : public gen::CardBase<Card> {
private:
    friend struct gen::CardBase<Card>;
};

} // namespace scalar_callback
