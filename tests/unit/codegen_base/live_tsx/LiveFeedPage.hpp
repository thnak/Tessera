// SPDX-License-Identifier: MIT
//
// Developer-owned half of the shipped `samples/live-feed` page in the `codegen_live_tsx` fixture.

#pragma once

#include "LiveFeedPage.g.hpp"

namespace demo {

class LiveFeedPage final : public gen::LiveFeedPageBase<LiveFeedPage> {
private:
    friend struct gen::LiveFeedPageBase<LiveFeedPage>;
};

} // namespace demo
