// SPDX-License-Identifier: MIT
//
// Developer half of the `codegen_state_updates_tsx` fixture: the `Self` of the generated base.

#pragma once

#include "Constants.g.hpp"

namespace demo {

class Constants final : public gen::ConstantsBase<Constants> {
private:
    friend struct gen::ConstantsBase<Constants>;
};

} // namespace demo
