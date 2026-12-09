// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_live_tsx` fixture (ADR-114). The TSX has no `bind::` member,
// so the class only exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Feed.g.hpp"

namespace demo {

class Feed final : public gen::FeedBase<Feed> {
private:
    friend struct gen::FeedBase<Feed>;
};

} // namespace demo
