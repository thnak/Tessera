// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_store_tsx` fixture (issue #1102). The TSX has no `bind::`
// member, so the class only exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Badge.g.hpp"

namespace demo {

class Badge final : public gen::BadgeBase<Badge> {
private:
    friend struct gen::BadgeBase<Badge>;
};

} // namespace demo
