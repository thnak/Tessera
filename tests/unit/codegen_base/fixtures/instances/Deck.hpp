// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Deck` slot fixture (ADR-040, #1179, #1180): the caller that puts a
// conditional, a list and a static node directly in the slot of `Panel`. Never regenerated.

#pragma once

#include "Deck.g.hpp"

namespace demo {

class Deck final : public gen::DeckBase<Deck> {
public:
private:
    friend struct gen::DeckBase<Deck>;
};

} // namespace demo
