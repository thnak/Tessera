// SPDX-License-Identifier: MIT

#include "Control.hpp"

namespace parity_handler_control {

void Control::run(const tessera::ui::Event& event) {
    (void)event;
    // The C++ twin of the preview body in Control.tsx: skip 2 (continue), stop at 4 (break),
    // then the early return when nothing was summed. The set_seen/set_total accessors accumulate
    // from the current cells exactly as TSX reads them.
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
    if (total() == 0) {
        return;
    }
    set_label("done");
}

} // namespace parity_handler_control
