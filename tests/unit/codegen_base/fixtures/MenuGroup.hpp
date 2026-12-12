// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library MenuGroup fixture (ADR-040): the library component has no
// bind:: region, so the class only names itself. Never regenerated.

#pragma once

#include "MenuGroup.g.hpp"

namespace topnav_overflow_demo {

class MenuGroup final : public gen::MenuGroupBase<MenuGroup> {
public:
private:
    friend struct gen::MenuGroupBase<MenuGroup>;
};

} // namespace topnav_overflow_demo
