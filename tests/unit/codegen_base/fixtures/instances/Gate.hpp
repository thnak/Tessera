// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Gate` slot fixture (ADR-040, #1171, #1176): the caller that puts a
// conditional directly in the slot of a static `Frame` instance and of per-item `Frame`
// instances. Never regenerated.

#pragma once

#include "Gate.g.hpp"

namespace demo {

class Gate final : public gen::GateBase<Gate> {
public:
private:
    friend struct gen::GateBase<Gate>;
};

} // namespace demo
