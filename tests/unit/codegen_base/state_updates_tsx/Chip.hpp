// SPDX-License-Identifier: MIT
//
// Developer half of the `codegen_state_updates_tsx` fixture: the `Self` of the generated base.

#pragma once

#include "Chip.g.hpp"

namespace demo {

class Chip final : public gen::ChipBase<Chip> {
private:
    friend struct gen::ChipBase<Chip>;
};

} // namespace demo
