// SPDX-License-Identifier: MIT

#include "tessera/app/app_runtime.hpp"
#include "tessera/appfw/storage.hpp"
#include "tessera/hal/filesystem.hpp"
#include "tessera/runtime/runtime_loop.hpp"

namespace tessera::app {

AppRuntime::AppRuntime(const WindowDeviceOptions& options)
    : io_(completions_),
      device_(options) {
    // A group with no usable device has no loop; the app still gets its queue, worker and stores.
    if (device_.available()) {
        device_.loop().set_completion_queue(&completions_);
        device_.set_completion_wake(&completions_);
    }
}

AppRuntime::~AppRuntime() {
    shutdown();
    if (device_.available()) {
        device_.loop().set_completion_queue(nullptr);
    }
}

appfw::Storage& AppRuntime::open_storage(const appfw::StorageConfig& config) {
    if (files_ == nullptr) {
        files_ = hal::create_native_file_system();
    }
    // A failure shows as the store's own I/O error on first use.
    [[maybe_unused]] const auto created = files_->create_directory(config.root);
    stores_.push_back(std::make_unique<appfw::Storage>(config, io_, *files_));
    return *stores_.back();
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
