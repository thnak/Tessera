// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Grid` in the `codegen_nested_list` fixture.

#pragma once

#include "Grid.g.hpp"

namespace demo {

class Grid final : public gen::GridBase<Grid> {
private:
    friend struct gen::GridBase<Grid>;
};

} // namespace demo
