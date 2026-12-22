// SPDX-License-Identifier: MIT

#include "Score.hpp"

namespace parity_block_memo {

void Score::bump(const tessera::ui::Event& event) {
    (void)event;
    // The C++ twin of the preview body in Score.tsx: `verdict`, the folded memo over `score`, is
    // the one of the rendered score, so it is computed before `set_score`, which assigns at once.
    const int doubled = score() * 2;
    set_score(score() + 4);
    const char* verdict = doubled >= 20 ? "high" : doubled >= 10 ? "mid" : "low";
    set_label(verdict);
}

template struct gen::ScoreBase<Score>;

} // namespace parity_block_memo
