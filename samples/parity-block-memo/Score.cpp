// SPDX-License-Identifier: MIT

#include "Score.hpp"

namespace parity_block_memo {

void Score::bump(const tessera::ui::Event& event) {
    (void)event;
    // The C++ twin of the preview body in Score.tsx: a `set` assigns immediately, exactly as
    // the generated handler does (designer section 2), so `verdict` — the folded memo over
    // `score` — is read after `set_score` has landed, for the just-set value.
    set_score(score() + 4);
    const int doubled = score() * 2;
    const char* verdict = doubled >= 20 ? "high" : doubled >= 10 ? "mid" : "low";
    set_label(verdict);
}

} // namespace parity_block_memo
