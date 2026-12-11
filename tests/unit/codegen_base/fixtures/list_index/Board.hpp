// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Board` list indexing fixture (ADR-040, issue #1610):
// tests/unit/list_index_fixture.hpp is the TSX, tests/golden/codegen/list_index/Board.g.hpp the
// committed base. Never regenerated.

#pragma once

#include "Board.g.hpp"

namespace list_index {

class Board final : public gen::BoardBase<Board> {
public:
private:
    friend struct gen::BoardBase<Board>;
};

} // namespace list_index
