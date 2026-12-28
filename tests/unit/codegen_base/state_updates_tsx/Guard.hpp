// SPDX-License-Identifier: MIT
//
// Developer half of the `codegen_state_updates_tsx` fixture: the `Self` of the generated base.

#pragma once

#include "Guard.g.hpp"

namespace demo {

class Guard final : public gen::GuardBase<Guard> {
private:
    friend struct gen::GuardBase<Guard>;
};

} // namespace demo
