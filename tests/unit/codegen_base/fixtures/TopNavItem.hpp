// SPDX-License-Identifier: MIT
//
// Developer-owned class of the TopNavItem runtime fixture (issue #1654, ADR-040): the item bases
// come from `library_topnav_lowering_tests --write`; this class is never regenerated.

#pragma once

#include "TopNavItem.g.hpp"

namespace topnav_demo {

class TopNavItem final : public gen::TopNavItemBase<TopNavItem> {
public:
private:
    friend struct gen::TopNavItemBase<TopNavItem>;
};

} // namespace topnav_demo
