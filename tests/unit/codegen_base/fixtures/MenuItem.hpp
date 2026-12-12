// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library MenuItem fixture (ADR-040): the library component has no
// bind:: region, so the class only names itself. Never regenerated.

#pragma once

#include "MenuItem.g.hpp"

namespace topnav_overflow_demo {

class MenuItem final : public gen::MenuItemBase<MenuItem> {
public:
private:
    friend struct gen::MenuItemBase<MenuItem>;
};

} // namespace topnav_overflow_demo
