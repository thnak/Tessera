// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Nest` multi-root fixture (ADR-040, ADR-133):
// tests/unit/multi_root_fixture.hpp is the TSX, tests/golden/codegen/multi_root/Nest.g.hpp the
// committed base. Never regenerated.

#pragma once

#include "Nest.g.hpp"

namespace multi_root {

class Nest final : public gen::NestBase<Nest> {
public:
private:
    friend struct gen::NestBase<Nest>;
};

} // namespace multi_root
