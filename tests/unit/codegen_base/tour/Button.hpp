// SPDX-License-Identifier: MIT

// Developer-owned class of the Tour runtime fixture (issue #1616, ADR-040): the generated Button
// base's Self type.

#pragma once

#include "Button.g.hpp"

namespace tour_demo {

class Button final : public gen::ButtonBase<Button> {
private:
    friend struct gen::ButtonBase<Button>;
};

} // namespace tour_demo
