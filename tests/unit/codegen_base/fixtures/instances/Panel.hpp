// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Panel` slot fixture (ADR-040, #1180): a callee whose Slot sits
// between a conditional before it and a conditional and a list after it. Never regenerated.

#pragma once

#include "Panel.g.hpp"

namespace demo {

class Panel final : public gen::PanelBase<Panel> {
public:
private:
    friend struct gen::PanelBase<Panel>;
};

} // namespace demo
