// SPDX-License-Identifier: MIT

// What a complete app needs around its windows (issue #1238): the window device and its loop, the
// completion queue with its cross-thread wake, the I/O worker whose results that queue delivers,
// and the per-iteration callbacks.
//
//   tessera::app::AppRuntime runtime(device_options);
//   tessera::app::WindowHost host(root, sheet, options, runtime.device(), &scheduler);
//   runtime.run(host, app, frames);
//   runtime.shutdown();
//
// Navigation and the text caret need no call: the host drives the `NavController` of its scheduler
// and follows the focused field. An app that wants its own wiring uses `attach`,
// `bind_behaviors` and `host.run` instead.
//
// Declare the runtime first: it must outlive every host, and every object an I/O job uses must
// live until `shutdown()` has returned.

#pragma once

#include "tessera/app/behavior_host.hpp"
#include "tessera/app/frame_hooks.hpp"
#include "tessera/app/window.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/worker_io_executor.hpp"

#include <memory>
#include <vector>

namespace tessera::appfw {
class Storage;
struct StorageConfig;
} // namespace tessera::appfw

namespace tessera::hal {
class FileSystem;
} // namespace tessera::hal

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

    // A store over `config` on this runtime's I/O worker and the native file system, whose root
    // directory is created. The runtime owns it: the reference lasts as long as the runtime, and
    // there is no file system or executor to keep alive. Each call opens a new store. Call it at
    // start-up: creating the directory blocks. Include `tessera/appfw/storage.hpp`.
    [[nodiscard]] appfw::Storage& open_storage(const appfw::StorageConfig& config);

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

    // Attaches this runtime and `component`'s behavior hooks to `host`, runs the window loop
    // (`frames` as `WindowHost::run`) and detaches the behaviors. `media` is what the component's
    // `Video` and `AudioPlayer` nodes play through (`PlatformMedia::host()`).
    template<class Component>
    WindowFrameStats run(WindowHost& host, Component& component, std::uint32_t frames = 0,
                         ui::media::MediaHost* media = nullptr) {
        attach(host);
        const BehaviorBinding<Component> behaviors(host, component, media);
        return host.run(frames);
    }

    // Calls `target.commit()` after the input of each iteration and before its frame. A
    // `NavController` does not need it (`NavControllerConfig::host_driven`). `target` is borrowed.
    template<class Target> FrameHooks::Id commit_each_frame(Target& target) {
        return hooks_.add([](void* user) { (void)static_cast<Target*>(user)->commit(); }, &target);
    }

    // Stops the I/O worker, waiting for jobs in flight up to the executor's deadline. Idempotent.
    void shutdown();

private:
    static void run_hooks(void* user);

    // Destroyed in reverse: the device stops using the queue before the worker and the queue go.
    runtime::CompletionQueue completions_;
    // Before `io_`, so a job still running while the worker stops has its file system.
    std::unique_ptr<hal::FileSystem> files_;
    runtime::WorkerIoExecutor io_;
    std::vector<std::unique_ptr<appfw::Storage>> stores_;
    FrameHooks hooks_;
    WindowDevice device_;
};

} // namespace tessera::app
