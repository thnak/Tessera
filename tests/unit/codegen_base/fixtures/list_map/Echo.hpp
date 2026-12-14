// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Echo` value map/reduce fixture (ADR-040, issue #1533):
// tests/unit/list_map_fixture.hpp is the TSX, tests/golden/codegen/list_map/Echo.g.hpp the
// committed base. Never regenerated.

#pragma once

#include "Echo.g.hpp"

namespace list_map {

class Echo final : public gen::EchoBase<Echo> {
public:
private:
    friend struct gen::EchoBase<Echo>;
};

} // namespace list_map
