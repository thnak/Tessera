// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library TopNav fixture (issue #1654, ADR-040): the demo page that
// places the data-driven overflow bar and the legacy children bar. Never regenerated.

#pragma once

#include "TopNavDemo.g.hpp"

namespace topnav_demo {

class TopNavDemo final : public gen::TopNavDemoBase<TopNavDemo> {
public:
private:
    friend struct gen::TopNavDemoBase<TopNavDemo>;
};

} // namespace topnav_demo
