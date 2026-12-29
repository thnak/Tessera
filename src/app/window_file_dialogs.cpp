// SPDX-License-Identifier: MIT

#include "shell_file_dialogs.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#include "window_async_effects.hpp"
#include "window_file_dialogs.hpp"
#include "window_impl.hpp"

#if defined(_WIN32)
#include "shell_win32.hpp"
#elif defined(__linux__) && !defined(__ANDROID__)
#include "shell_linux.hpp"
#endif

#include <utility>

namespace tessera::app::detail {

WindowFileDialogs::WindowFileDialogs(hal::Platform* platform, runtime::CompletionQueue& completions,
                                     runtime::RuntimeLoop& loop)
    : platform_(platform),
      completions_(completions),
      loop_(loop) {}

WindowFileDialogs::~WindowFileDialogs() = default;

void WindowFileDialogs::start() {
    started_ = true;
#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))
    executor_ = std::make_unique<runtime::WorkerIoExecutor>(
        completions_, runtime::WorkerIoExecutor::Config{1, 1, 4});
#if defined(_WIN32)
    if (platform_ != nullptr) {
        backend_ = appfw::create_win32_shell_backend(*platform_, *executor_, completions_);
    }
#else
    backend_ = appfw::create_linux_shell_backend(*executor_, completions_);
#endif
    if (backend_ != nullptr) {
        dialogs_ = std::make_unique<ShellFileDialogs>(
            *backend_, completions_,
            [](void* loop) { static_cast<runtime::RuntimeLoop*>(loop)->request_frame(); }, &loop_);
    }
#endif
}

bool WindowFileDialogs::open(ui::behavior::FileDialogRequest request, Done done) {
    if (!started_) {
        start();
    }
    return dialogs_ != nullptr && dialogs_->open(std::move(request), std::move(done));
}

} // namespace tessera::app::detail

namespace tessera::app {

ui::behavior::FileDialogHost& WindowHost::file_dialogs() {
    detail::WindowAsyncEffects& async = *impl_->group->async_;
    if (async.file_dialogs == nullptr) {
        async.file_dialogs = std::make_unique<detail::WindowFileDialogs>(
            impl_->group->platform(), async.completions, impl_->group->loop());
    }
    return *async.file_dialogs;
}

} // namespace tessera::app
