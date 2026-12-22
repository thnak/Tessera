// SPDX-License-Identifier: MIT
//
// Developer half of the `codegen_state_updates_tsx` fixture: the `Self` of the generated base.

#pragma once

#include "Latest.g.hpp"

namespace demo {

class Latest final : public gen::LatestBase<Latest> {
private:
    friend struct gen::LatestBase<Latest>;
};

} // namespace demo
