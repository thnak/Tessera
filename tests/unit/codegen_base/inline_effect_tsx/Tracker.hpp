// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_inline_effect_tsx` fixture (#1235): the generated base owns
// the inline effect body and its inline cleanup, so the class only satisfies the ADR-040 contract.

#pragma once

#include "Tracker.g.hpp"

namespace demo {

class Tracker final : public gen::TrackerBase<Tracker> {
private:
    friend struct gen::TrackerBase<Tracker>;
};

} // namespace demo
