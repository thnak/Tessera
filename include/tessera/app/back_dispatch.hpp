// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tessera::app {

// What the host did with the last BackRequested input (docs/specs/studio-device-profiles-v1.md
// section 4): the topmost dismissible overlay, else the app's back handler (a route pop), else
// nothing took it. `Unhandled` is the result the embedding host acts on: a desktop host ignores
// it, a mobile host closes the app.
enum class BackDispatch : std::uint8_t {
    None, // no BackRequested has reached the host yet
    OverlayDismissed,
    HandlerConsumed,
    Unhandled,
};

// The app's route-level Back: returns true when it consumed the request (a route or modal was
// popped). Plain function pointer plus context, so the input path allocates nothing.
using BackHandler = bool (*)(void* user);

} // namespace tessera::app
