// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library Icon fixture (ADR-040): the library component has no bind::
// region, so the class only names itself. Never regenerated.

#pragma once

#include "Icon.g.hpp"

namespace topnav_overflow_demo {

class Icon final : public gen::IconBase<Icon> {
public:
private:
    friend struct gen::IconBase<Icon>;
};

} // namespace topnav_overflow_demo
