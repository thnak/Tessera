// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_join_tsx` fixture (ADR-124 slice 6): the TSX has only
// inline handlers, so the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "FanFail.g.hpp"

namespace demo {

class FanFail final : public gen::FanFailBase<FanFail> {
private:
    friend struct gen::FanFailBase<FanFail>;
};

} // namespace demo
