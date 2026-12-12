// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library MenuSeparator fixture (ADR-040): the library component has
// no bind:: region, so the class only names itself. Never regenerated.

#pragma once

#include "MenuSeparator.g.hpp"

namespace topnav_overflow_demo {

class MenuSeparator final : public gen::MenuSeparatorBase<MenuSeparator> {
public:
private:
    friend struct gen::MenuSeparatorBase<MenuSeparator>;
};

} // namespace topnav_overflow_demo
