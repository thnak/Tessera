// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/window_event.hpp"

#include <cstdint>

// The window notices a behavior can listen to (`useWindowEvent`, ADR-110, #1527): the three
// browser `window` events whose source the host already has. A notice is a state notification, not
// an input event: the host coalesces it to one per kind per driver iteration and delivers it right
// after the queued input, on the UI thread, so a burst of resizes is one `resize`, not one per
// pixel. `online`/`offline` have no source until a connectivity service exists and are not notices.
namespace tessera::app {

enum class WindowNotice : std::uint8_t {
    Resize, // the client size or the scale factor changed
    Focus,  // the window gained keyboard focus
    Blur,   // the window lost keyboard focus
};

// `user` is whatever the installer passed. Must not block.
using WindowNoticeHook = void (*)(void* user, WindowNotice notice);

// The reserved binding id a host dispatches to a component for this notice (`useWindowEvent`).
[[nodiscard]] constexpr std::uint32_t window_notice_binding(WindowNotice notice) {
    using ui::behavior::WindowEventKind;
    return ui::behavior::window_event_binding(
        notice == WindowNotice::Resize  ? WindowEventKind::Resize
        : notice == WindowNotice::Focus ? WindowEventKind::Focus
                                        : WindowEventKind::Blur);
}

} // namespace tessera::app
