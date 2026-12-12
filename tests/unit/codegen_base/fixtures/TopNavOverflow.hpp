// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library TopNavOverflow fixture (ADR-040): the library component has
// no bind:: region, so the class only names itself. Never regenerated.

#pragma once

#include "TopNavOverflow.g.hpp"

namespace topnav_overflow_demo {

class TopNavOverflow final : public gen::TopNavOverflowBase<TopNavOverflow> {
public:
private:
    friend struct gen::TopNavOverflowBase<TopNavOverflow>;
};

} // namespace topnav_overflow_demo
