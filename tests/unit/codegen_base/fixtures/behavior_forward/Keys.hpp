// SPDX-License-Identifier: MIT
//
// Developer-owned class of the behavior forwarding fixture (issue #1183, ADR-040): the class only
// names itself, the generated base is behavior_forward_tests' output. Never regenerated.

#pragma once

#include "Keys.g.hpp"

namespace behavior_forward {

class Keys final : public gen::KeysBase<Keys> {
public:
private:
    friend struct gen::KeysBase<Keys>;
};

} // namespace behavior_forward
