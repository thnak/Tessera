// SPDX-License-Identifier: MIT
//
// Developer-owned class of the TopNav runtime fixture (issue #1654, ADR-040): the overflow bar's
// bases come from `library_topnav_lowering_tests --write`; this class is never regenerated.

#pragma once

#include "TopNav.g.hpp"

namespace topnav_demo {

class TopNav final : public gen::TopNavBase<TopNav> {
public:
private:
    friend struct gen::TopNavBase<TopNav>;
};

} // namespace topnav_demo
