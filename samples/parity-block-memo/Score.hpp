// SPDX-License-Identifier: MIT
// Developer-owned half of the block-memo parity sample (ADR-040, issue #1533 slice D). The
// generated base Score.g.hpp is written into the build directory from Score.tsx by
// tessera_codegen --write.
#pragma once

#include "Score.g.hpp"

namespace parity_block_memo {

class Score final : public gen::ScoreBase<Score> {
private:
    friend struct gen::ScoreBase<Score>;

    // bind::bump (Score.tsx): the C++ twin of the preview body.
    void bump(const tessera::ui::Event& event);
};

// The base's member bodies are compiled once, in Score.cpp.
extern template struct gen::ScoreBase<Score>;

} // namespace parity_block_memo
