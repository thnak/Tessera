// SPDX-License-Identifier: MIT
//
// The device thread of one audio stream (issue #1303). It moves samples from the stream's queue to
// the default endpoint and reports what has been heard. It sleeps without a timer while the stream
// is stopped, and stops the device when it has run dry for a while.
//
// The endpoint may change under it. When the default device changes, or the one in use disappears,
// the stream is lost at once, so the player's clock goes on without it; the thread opens the new
// default and offers it. Without one it sleeps until the system announces an endpoint or the owner
// calls something. A paused stream does not even wake for the announcement.

#pragma once

#include "../../../hal/audio/audio_stream_queue.hpp"
#include "../win32_handle.hpp"
#include "wasapi_client.hpp"

#include <atomic>
#include <memory>

namespace tessera::platform::windows {

// How the thread opens the default endpoint; a test puts a machine without one in its place.
using OpenEndpoint = decltype(&WasapiClient::open);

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
    std::atomic<OpenEndpoint> open_endpoint{&WasapiClient::open};

    void wake() const noexcept {
        SetEvent(command.get());
    }
};

// The thread's body: returns once the queue is closed.
void run_wasapi_stream(const std::shared_ptr<WasapiStreamState>& state) noexcept;

} // namespace tessera::platform::windows
