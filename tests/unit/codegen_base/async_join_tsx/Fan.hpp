// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_join_tsx` fixture (ADR-124 slice 6): the TSX has only
// inline handlers, so the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Fan.g.hpp"

namespace demo {

class Fan final : public gen::FanBase<Fan> {
private:
    friend struct gen::FanBase<Fan>;
};

} // namespace demo
