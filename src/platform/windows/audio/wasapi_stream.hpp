// SPDX-License-Identifier: MIT
//
// The device thread of one audio stream (issue #1303). It moves samples from the stream's queue to
// the default endpoint and reports what has been heard. It sleeps without a timer while the stream
// is stopped, and stops the device when it has run dry for a while.
//
// The endpoint may change under it: when the default device changes, or the one in use disappears,
// the thread opens the new default and plays on. Only when there is none left is the stream lost.

#pragma once

#include "../../../hal/audio/audio_stream_queue.hpp"
#include "../win32_handle.hpp"

#include <atomic>
#include <memory>

namespace tessera::platform::windows {

struct WasapiStreamState {
    explicit WasapiStreamState(const hal::AudioStreamConfig& config)
        : queue(config) {}

    hal::AudioStreamQueue queue;
    UniqueHandle command = make_event(); // a call of the owner the device thread has to see
    // The device ran dry (or has not started): the next write has to wake the thread.
    std::atomic<bool> dry{true};
    std::atomic<bool> endpoint_changed{false};
    // Endpoints opened so far, for diagnostics and tests.
    std::atomic<unsigned> endpoints_opened{0};

    void wake() const noexcept {
        SetEvent(command.get());
    }
};

// The thread's body: returns once the queue is closed or lost.
void run_wasapi_stream(const std::shared_ptr<WasapiStreamState>& state) noexcept;

} // namespace tessera::platform::windows
