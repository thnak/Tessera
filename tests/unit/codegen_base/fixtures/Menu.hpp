// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library Menu fixture (ADR-040): the library component has no bind::
// region, so the class only names itself. Never regenerated.

#pragma once

#include "Menu.g.hpp"

namespace topnav_overflow_demo {

class Menu final : public gen::MenuBase<Menu> {
public:
private:
    friend struct gen::MenuBase<Menu>;
};

} // namespace topnav_overflow_demo
