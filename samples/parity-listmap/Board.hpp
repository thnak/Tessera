// SPDX-License-Identifier: MIT
// Developer-owned half of the value map/reduce parity sample (ADR-040, issue #1533). The generated
// base Board.g.hpp is written into the build directory from Board.tsx by tessera_codegen --write.
#pragma once

#include "Board.g.hpp"

namespace parity_listmap {

class Board final : public gen::BoardBase<Board> {
private:
    friend struct gen::BoardBase<Board>;

    // bind::sum (Board.tsx): the C++ twin of the preview body.
    void sum(const tessera::ui::Event& event);
};

// The base's member bodies are compiled once, in Board.cpp.
extern template struct gen::BoardBase<Board>;

} // namespace parity_listmap
