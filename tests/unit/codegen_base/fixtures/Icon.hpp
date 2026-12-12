// SPDX-License-Identifier: MIT
//
// Developer-owned class of the Icon runtime fixture (issue #1654, ADR-040): the bases come from
// `library_topnav_lowering_tests --write`; this class is never regenerated.

#pragma once

#include "Icon.g.hpp"

namespace topnav_demo {

class Icon final : public gen::IconBase<Icon> {
public:
private:
    friend struct gen::IconBase<Icon>;
};

} // namespace topnav_demo
