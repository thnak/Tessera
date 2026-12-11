// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Box` multi-root fixture (ADR-040, ADR-133):
// tests/unit/multi_root_fixture.hpp is the TSX, tests/golden/codegen/multi_root/Box.g.hpp the
// committed base. Never regenerated.

#pragma once

#include "Box.g.hpp"

namespace multi_root {

class Box final : public gen::BoxBase<Box> {
public:
private:
    friend struct gen::BoxBase<Box>;
};

} // namespace multi_root
