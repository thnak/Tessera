// SPDX-License-Identifier: MIT
//
// The deterministic fake attach context of spec section 11.1 (`element::testing::FakeContext`): a
// `CustomElementContext` whose frame facts come from a `runtime::ManualClock`, advanced explicitly
// by the test. No window, no GPU, no wall clock. Placement mirrors the repo's other fake seams:
// app-level fakes live under `include/tessera/testing/`; this one is element-specific, so it sits
// with the element headers. A `FakeElement` test double belongs in the test file, not here
// (precedent: canvas tests define their marker surface locally).

#pragma once

#include "tessera/element/context.hpp"
#include "tessera/element/frame_info.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/runtime/clock.hpp"

#include <cstdint>

namespace tessera::element::testing {

class FakeContext {
public:
    FakeContext(const ElementManifest& manifest, double start_seconds = 0.0,
                float refresh_hz = 60.0f, float scale = 1.0f)
        : manifest_(manifest),
          clock_(start_seconds),
          refresh_hz_(refresh_hz),
          scale_(scale) {}

    FakeContext(const FakeContext&) = delete;
    FakeContext& operator=(const FakeContext&) = delete;

    [[nodiscard]] CustomElementContext& context() {
        return context_;
    }

    // Advance the manual clock and bump the frame index.
    void advance(double seconds) {
        clock_.advance(seconds);
        ++frame_index_;
    }

    [[nodiscard]] FrameInfo frame() const {
        return FrameInfo{clock_.now_seconds(), frame_index_, refresh_hz_, scale_};
    }
    [[nodiscard]] runtime::ManualClock& clock() {
        return clock_;
    }
    [[nodiscard]] std::uint64_t frame_index() const {
        return frame_index_;
    }

private:
    const ElementManifest& manifest_;
    runtime::ManualClock clock_;
    float refresh_hz_ = 60.0f;
    float scale_ = 1.0f;
    std::uint64_t frame_index_ = 0;
    CustomElementContext context_{manifest_,
                                  FrameInfo{clock_.now_seconds(), 0, refresh_hz_, scale_}};
};

} // namespace tessera::element::testing
