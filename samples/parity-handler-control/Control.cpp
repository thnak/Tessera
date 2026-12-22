// SPDX-License-Identifier: MIT

#include "Control.hpp"

namespace parity_handler_control {

void Control::run(const tessera::ui::Event& event) {
    (void)event;
    // The C++ twin of the preview body in Control.tsx: skip 2 (continue), stop at 4 (break),
    // then the early return when nothing was summed before this click. C++ accessors are live, so
    // they accumulate like the TSX updaters, and the total the TSX closure reads is taken first
    // (docs/specs/state-updates-v1.md section 3).
    const int rendered_total = total();
    set_label("running");
    for (const int x : items()) {
        if (x == 2) {
            continue;
        }
        if (x == 4) {
            break;
        }
        set_seen(seen() + 1);
        set_total(total() + x);
    }
    if (rendered_total == 0) {
        return;
    }
    set_label("done");
}

template struct gen::ControlBase<Control>;

} // namespace parity_handler_control
