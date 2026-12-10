// SPDX-License-Identifier: MIT
// Developer class of the `Turntable` fixture (ADR-040, ADR-126): a page with a clock driven Stage.
#pragma once

#include "Turntable.g.hpp"

namespace demo {

class Turntable final : public gen::TurntableBase<Turntable> {
private:
    friend struct gen::TurntableBase<Turntable>;
    // The button's `onClick` is an inline handler the generated base runs itself.
};

} // namespace demo
