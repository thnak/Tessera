// SPDX-License-Identifier: MIT
//
// Developer half of the `codegen_state_updates_tsx` fixture: the `Self` of the generated base.

#pragma once

#include "Effects.g.hpp"

namespace demo {

class Effects final : public gen::EffectsBase<Effects> {
private:
    friend struct gen::EffectsBase<Effects>;
};

} // namespace demo
