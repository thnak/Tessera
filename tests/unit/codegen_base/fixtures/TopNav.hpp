// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library TopNav fixture (ADR-040): the library component has no
// bind:: region, so the class only names itself. Never regenerated.

#pragma once

#include "TopNav.g.hpp"

namespace topnav_overflow_demo {

class TopNav final : public gen::TopNavBase<TopNav> {
public:
private:
    friend struct gen::TopNavBase<TopNav>;
};

} // namespace topnav_overflow_demo
