// SPDX-License-Identifier: MIT
//
// Developer half of the `codegen_state_updates_tsx` fixture: the `Self` of the generated base.

#pragma once

#include "Reducing.g.hpp"

namespace demo {

class Reducing final : public gen::ReducingBase<Reducing> {
private:
    friend struct gen::ReducingBase<Reducing>;
};

} // namespace demo
