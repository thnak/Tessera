// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Rows` in the `codegen_nested_list` fixture.

#pragma once

#include "Rows.g.hpp"

namespace demo {

class Rows final : public gen::RowsBase<Rows> {
private:
    friend struct gen::RowsBase<Rows>;
};

} // namespace demo
