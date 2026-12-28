// SPDX-License-Identifier: MIT
//
// Developer half of the `codegen_state_updates_tsx` fixture: the `Self` of the generated base.

#pragma once

#include "Chips.g.hpp"

namespace demo {

class Chips final : public gen::ChipsBase<Chips> {
private:
    friend struct gen::ChipsBase<Chips>;
};

} // namespace demo
