// SPDX-License-Identifier: MIT
//
// Developer-owned class of the behavior forwarding fixture (issue #1183, ADR-040): the class only
// names itself, the generated base is behavior_forward_tests' output. Never regenerated.

#pragma once

#include "Button.g.hpp"

namespace behavior_forward {

class Button final : public gen::ButtonBase<Button> {
public:
private:
    friend struct gen::ButtonBase<Button>;
};

} // namespace behavior_forward
