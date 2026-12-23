// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_iteration` fixture (issue #1533). The TSX has only inline
// handlers, so the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Deck.g.hpp"

namespace demo {

class Deck final : public gen::DeckBase<Deck> {
private:
    friend struct gen::DeckBase<Deck>;
};

} // namespace demo
