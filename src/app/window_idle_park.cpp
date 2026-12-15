// SPDX-License-Identifier: MIT

// The settled park's prompt-wake queries: the next caret visibility flip and whether a glyph
// scale step is still in flight. Split out of window_impl.hpp, which is at its size budget:
// the declarations stay on `WindowHost::Impl` (the data - `caret`, the group text stack -
// lives there), and these two definitions move here.

#include "window_impl.hpp"

#include <limits>

namespace tessera::app {

double WindowHost::Impl::caret_wait_seconds() const {
    if (!caret.active()) {
        return std::numeric_limits<double>::infinity();
    }
    const double wait = caret.next_transition_seconds() - caret_now_seconds();
    return wait > 0.0 ? wait : 0.0;
}

bool WindowHost::Impl::scale_step_pending() const noexcept {
    const detail::TextStack* stack = group != nullptr ? group->text() : nullptr;
    return stack != nullptr && stack->scale_executor != nullptr &&
           stack->renderer->render_scale_step_pending();
}

} // namespace tessera::app
