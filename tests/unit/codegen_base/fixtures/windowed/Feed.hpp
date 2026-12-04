// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Feed` fixture for the windowed-list tests (ADR-087 amendment 1).
// No `bind::` members. Never regenerated.

#pragma once

#include "Feed.g.hpp"

namespace winfeed {

class Feed final : public gen::FeedBase<Feed> {
private:
    friend struct gen::FeedBase<Feed>;
};

} // namespace winfeed
