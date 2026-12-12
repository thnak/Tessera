// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library TopNavDemo fixture (ADR-040): the library component has no
// bind:: region, so the class only names itself. Never regenerated.

#pragma once

#include "TopNavDemo.g.hpp"

namespace topnav_overflow_demo {

class TopNavDemo final : public gen::TopNavDemoBase<TopNavDemo> {
public:
private:
    friend struct gen::TopNavDemoBase<TopNavDemo>;
};

} // namespace topnav_overflow_demo
