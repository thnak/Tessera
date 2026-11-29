// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Switch` in the `library_toggle_uncontrolled` fixture (#1048). The TSX
// has only inline handlers, so there is nothing to define.

#pragma once

#include "Switch.g.hpp"

namespace toggle_uncontrolled {

class Switch final : public gen::SwitchBase<Switch> {
private:
    friend struct gen::SwitchBase<Switch>;
};

} // namespace toggle_uncontrolled
