// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Board` value map/reduce fixture (ADR-040, issue #1533):
// tests/unit/list_map_fixture.hpp is the TSX, tests/golden/codegen/list_map/Board.g.hpp the
// committed base. Never regenerated.

#pragma once

#include "Board.g.hpp"

namespace list_map {

class Board final : public gen::BoardBase<Board> {
public:
private:
    friend struct gen::BoardBase<Board>;
};

} // namespace list_map
