// SPDX-License-Identifier: MIT
//
// Developer-owned class of the MenuItem runtime fixture (issue #1654, ADR-040): the bases come from
// `library_topnav_lowering_tests --write`; this class is never regenerated.

#pragma once

#include "MenuItem.g.hpp"

namespace topnav_demo {

class MenuItem final : public gen::MenuItemBase<MenuItem> {
public:
private:
    friend struct gen::MenuItemBase<MenuItem>;
};

} // namespace topnav_demo
