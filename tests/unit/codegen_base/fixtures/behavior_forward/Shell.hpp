// SPDX-License-Identifier: MIT
//
// Developer-owned class of the behavior forwarding fixture (issue #1183, ADR-040): the class only
// names itself, the generated base is behavior_forward_tests' output. Never regenerated.

#pragma once

#include "Shell.g.hpp"

namespace behavior_forward {

class Shell final : public gen::ShellBase<Shell> {
public:
private:
    friend struct gen::ShellBase<Shell>;
};

} // namespace behavior_forward
