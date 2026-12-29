// SPDX-License-Identifier: MIT

#include "tessera/app/app_runtime.hpp"
#include "tessera/runtime/runtime_loop.hpp"

namespace tessera::app {

AppRuntime::AppRuntime(const WindowDeviceOptions& options)
    : io_(completions_),
      device_(options) {
    device_.loop().set_completion_queue(&completions_);
    device_.set_completion_wake(&completions_);
}

AppRuntime::~AppRuntime() {
    shutdown();
    device_.set_completion_wake(nullptr);
    device_.loop().set_completion_queue(nullptr);
}

void AppRuntime::attach(WindowHost& host) {
    host.set_frame_hook(&AppRuntime::run_hooks, this);
}

void AppRuntime::shutdown() {
    io_.shutdown();
}

void AppRuntime::run_hooks(void* user) {
    static_cast<AppRuntime*>(user)->hooks_.run();
}

} // namespace tessera::app
