// SPDX-License-Identifier: MIT
//
// Developer-owned class of the Menu runtime fixture (issue #1654, ADR-040): the bases come from
// `library_topnav_lowering_tests --write`; this class is never regenerated.

#pragma once

#include "Menu.g.hpp"

namespace topnav_demo {

class Menu final : public gen::MenuBase<Menu> {
public:
private:
    friend struct gen::MenuBase<Menu>;
};

} // namespace topnav_demo
