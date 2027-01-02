// SPDX-License-Identifier: MIT
//
// Developer half of the `codegen_voyage_gaps` fixture: the `Self` of the generated base.

#pragma once

#include "Gaps.g.hpp"

namespace demo {

class Gaps final : public gen::GapsBase<Gaps> {
private:
    friend struct gen::GapsBase<Gaps>;
};

} // namespace demo
