// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library TopNavItem fixture (ADR-040): the library component has no
// bind:: region, so the class only names itself. Never regenerated.

#pragma once

#include "TopNavItem.g.hpp"

namespace topnav_overflow_demo {

class TopNavItem final : public gen::TopNavItemBase<TopNavItem> {
public:
private:
    friend struct gen::TopNavItemBase<TopNavItem>;
};

} // namespace topnav_overflow_demo
