// SPDX-License-Identifier: MIT
//
// Prefetch on reactivation (#1859, ADR-147 decision 4). Kept in its own translation unit so the
// pause/resume state machine in window_lifecycle.cpp stays within the file-size budget and needs
// neither the text nor the image stack's definition.

#include "tessera/app/window_device.hpp"
#include "window_image.hpp"
#include "window_internal.hpp"

namespace tessera::app::detail {

void prefetch_on_resume(WindowDevice& group) noexcept {
    // Best-effort and single-flight per stack: a resume during an in-flight warm coalesces, and a
    // refused executor post is a counted no-op. Nothing here wakes a frame, because a warmed page
    // changes no pixel and a static scene must park (ADR-019). A first-post allocation failure is
    // swallowed at this event-handling boundary, like the async decode wake.
    try {
        if (TextStack* text = group.text(); text != nullptr) {
            text->prefetch_font_bytes();
        }
        if (ImageStack* images = group.image(); images != nullptr) {
            images->prefetch_assets();
        }
    } catch (...) {
        // A reactivation prefetch is an optimisation; it never unwinds the window event loop.
    }
}

} // namespace tessera::app::detail
