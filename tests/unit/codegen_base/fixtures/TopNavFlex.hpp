// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library TopNavFlex fixture (ADR-040): the library component has no
// bind:: region, so the class only names itself. Never regenerated.

#pragma once

#include "TopNavFlex.g.hpp"

namespace topnav_overflow_demo {

class TopNavFlex final : public gen::TopNavFlexBase<TopNavFlex> {
public:
private:
    friend struct gen::TopNavFlexBase<TopNavFlex>;
};

} // namespace topnav_overflow_demo
