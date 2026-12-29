// SPDX-License-Identifier: MIT

// What a complete app needs around its windows (issue #1238): the window device and its loop, the
// completion queue with its cross-thread wake, the I/O worker whose results that queue delivers,
// and the per-iteration callbacks.
//
//   tessera::app::AppRuntime runtime(device_options);
//   tessera::app::WindowHost host(root, sheet, options, runtime.device(), &scheduler);
//   runtime.attach(host);
//   runtime.commit_each_frame(navigation);
//   host.run(frames);
//   runtime.shutdown();
//
// Declare the runtime first: it must outlive every host, and every object an I/O job uses must
// live until `shutdown()` has returned.

#pragma once

#include "tessera/app/frame_hooks.hpp"
#include "tessera/app/window.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/worker_io_executor.hpp"

namespace tessera::app {

class AppRuntime final {
public:
    explicit AppRuntime(const WindowDeviceOptions& options);
    ~AppRuntime();

    AppRuntime(const AppRuntime&) = delete;
    AppRuntime& operator=(const AppRuntime&) = delete;
    AppRuntime(AppRuntime&&) = delete;
    AppRuntime& operator=(AppRuntime&&) = delete;

    [[nodiscard]] bool available() const {
        return device_.available();
    }
    [[nodiscard]] WindowDevice& device() noexcept {
        return device_;
    }
    // Drained by the window loop every tick; a post from any thread ends an idle park.
    [[nodiscard]] runtime::CompletionQueue& completions() noexcept {
        return completions_;
    }
    [[nodiscard]] runtime::IoTaskExecutor& io() noexcept {
        return io_;
    }

    // Takes `host`'s frame hook to run this runtime's hooks; add yours with `add_frame_hook`
    // rather than `set_frame_hook`. `host` must be a window of `device()`. With several attached
    // windows each hook runs once per window iteration.
    void attach(WindowHost& host);

    FrameHooks::Id add_frame_hook(FrameHooks::Hook hook, void* user) {
        return hooks_.add(hook, user);
    }
    void remove_frame_hook(FrameHooks::Id id) noexcept {
        hooks_.remove(id);
    }

    // Calls `target.commit()` after the input of each iteration and before its frame, which is the
    // frame boundary a `NavController` publishes a route at. `target` is borrowed.
    template<class Target> FrameHooks::Id commit_each_frame(Target& target) {
        return hooks_.add([](void* user) { (void)static_cast<Target*>(user)->commit(); }, &target);
    }

    // Stops the I/O worker, waiting for jobs in flight up to the executor's deadline. Idempotent.
    void shutdown();

private:
    static void run_hooks(void* user);

    // Destroyed in reverse: the device stops using the queue before the worker and the queue go.
    runtime::CompletionQueue completions_;
    runtime::WorkerIoExecutor io_;
    FrameHooks hooks_;
    WindowDevice device_;
};

} // namespace tessera::app
