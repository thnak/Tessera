// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Pair` multi-root fixture (ADR-040, ADR-132):
// tests/unit/multi_root_fixture.hpp is the TSX, tests/golden/codegen/multi_root/Pair.g.hpp the
// committed base. Never regenerated.

#pragma once

#include "Pair.g.hpp"

namespace multi_root {

class Pair final : public gen::PairBase<Pair> {
public:
private:
    friend struct gen::PairBase<Pair>;
};

} // namespace multi_root
