// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Board` in the `codegen_nested_list` fixture.

#pragma once

#include "Board.g.hpp"

namespace demo {

class Board final : public gen::BoardBase<Board> {
private:
    friend struct gen::BoardBase<Board>;
};

} // namespace demo
