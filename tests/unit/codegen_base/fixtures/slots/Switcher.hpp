// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Switcher` slot fixture (ADR-040, ADR-131):
// tests/unit/slots_fixture.hpp is the TSX, tests/golden/codegen/slots/Switcher.g.hpp the committed
// base. Never regenerated.

#pragma once

#include "Switcher.g.hpp"

namespace slots {

class Switcher final : public gen::SwitcherBase<Switcher> {
public:
private:
    friend struct gen::SwitcherBase<Switcher>;
};

} // namespace slots
