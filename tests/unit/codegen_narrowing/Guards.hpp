// SPDX-License-Identifier: MIT
// Developer class of the `Guards` fixture (ADR-040, issue #1533).
#pragma once

#include "Guards.g.hpp"

namespace demo {

class Guards final : public gen::GuardsBase<Guards> {
private:
    friend struct gen::GuardsBase<Guards>;
};

} // namespace demo
