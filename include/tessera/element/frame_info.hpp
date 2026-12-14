// SPDX-License-Identifier: MIT
//
// Deterministic frame facts carried into `on_attach`/`on_update` (spec section 5.1): monotonic
// time in seconds, the frame index, the display refresh rate, and the device pixel scale. Tests
// drive it from a `runtime::ManualClock` through `testing::FakeContext` (section 11.1), so no
// element code ever reads a wall clock.

#pragma once

#include <cstdint>

namespace tessera::element {

struct FrameInfo {
    double now_seconds = 0.0;
    std::uint64_t frame_index = 0;
    float refresh_hz = 60.0f;
    float scale = 1.0f;
};

} // namespace tessera::element
