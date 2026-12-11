// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Rows` list indexing fixture (ADR-040, issue #1610):
// tests/unit/list_index_fixture.hpp is the TSX, tests/golden/codegen/list_index/Rows.g.hpp the
// committed base. Never regenerated.

#pragma once

#include "Rows.g.hpp"

namespace list_index {

class Rows final : public gen::RowsBase<Rows> {
public:
private:
    friend struct gen::RowsBase<Rows>;
};

} // namespace list_index
