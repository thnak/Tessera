// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_join_tsx` fixture (ADR-124 slice 6): the TSX has only
// inline handlers, so the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Racer.g.hpp"

namespace demo {

class Racer final : public gen::RacerBase<Racer> {
private:
    friend struct gen::RacerBase<Racer>;
};

} // namespace demo
