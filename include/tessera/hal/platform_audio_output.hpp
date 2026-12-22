// SPDX-License-Identifier: MIT
//
// The platform's audio device behind the `audio_output.hpp` seam (issue #1303): WASAPI on Windows.
// The other platforms have none yet and return null, which plays every source without sound.

#pragma once

#include "tessera/hal/audio_output.hpp"

#include <memory>

namespace tessera::hal {

// Cheap: no device is touched before the first `open`. Destroy it after its streams; the
// destructor waits for their device threads to end.
//
// The endpoint is opened on the stream's own thread, so `open` succeeds without one: a machine with
// no audio device answers with a stream that reports `lost()` shortly after its first `start`, and
// that can `recover()` once there is one.
[[nodiscard]] std::unique_ptr<AudioOutput> create_audio_output();

} // namespace tessera::hal
