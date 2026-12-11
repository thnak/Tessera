// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Lines` multi-root fixture (ADR-040, ADR-133):
// tests/unit/multi_root_fixture.hpp is the TSX, tests/golden/codegen/multi_root/Lines.g.hpp the
// committed base. Never regenerated.

#pragma once

#include "Lines.g.hpp"

namespace multi_root {

class Lines final : public gen::LinesBase<Lines> {
public:
private:
    friend struct gen::LinesBase<Lines>;
};

} // namespace multi_root
