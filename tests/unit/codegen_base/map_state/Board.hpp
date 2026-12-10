// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_map_state` fixture (ADR-111 item 4). The TSX has only inline
// handlers, so the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Board.g.hpp"

namespace demo {

class Board final : public gen::BoardBase<Board> {
private:
    friend struct gen::BoardBase<Board>;
};

} // namespace demo
