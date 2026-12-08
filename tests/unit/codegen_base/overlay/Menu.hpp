// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_overlay` fixture (ADR-081). The TSX has no `bind::` member,
// so the class only exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Menu.g.hpp"

namespace demo {

class Menu final : public gen::MenuBase<Menu> {
private:
    friend struct gen::MenuBase<Menu>;
};

} // namespace demo
