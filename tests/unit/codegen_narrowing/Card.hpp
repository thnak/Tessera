// SPDX-License-Identifier: MIT
// Developer class of the `Card` fixture (ADR-040, issue #1533).
#pragma once

#include "Card.g.hpp"

namespace demo {

class Card final : public gen::CardBase<Card> {
private:
    friend struct gen::CardBase<Card>;
};

} // namespace demo
