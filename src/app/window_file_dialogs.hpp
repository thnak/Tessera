// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/file_dialog_host.hpp"

#include <memory>

namespace tessera::hal {
class Platform;
}
namespace tessera::runtime {
class CompletionQueue;
class RuntimeLoop;
class WorkerIoExecutor;
} // namespace tessera::runtime
namespace tessera::appfw {
class ShellBackend;
}

namespace tessera::app::detail {

class ShellFileDialogs;

// A window group's file dialogs: its own worker (a dialog blocks a thread while it is up), the
// platform's shell back end and the service over it, all made when the first dialog is asked for,
// so an application that never asks starts no thread.
class WindowFileDialogs final : public ui::behavior::FileDialogHost {
public:
    // Everything here is the group's and must outlive this object. `platform` may be null.
    WindowFileDialogs(hal::Platform* platform, runtime::CompletionQueue& completions,
                      runtime::RuntimeLoop& loop);
    ~WindowFileDialogs() override;

    bool open(ui::behavior::FileDialogRequest request, Done done) override;

private:
    void start();

    [[maybe_unused]] hal::Platform* platform_; // read by the Win32 back end only
    runtime::CompletionQueue& completions_;
    runtime::RuntimeLoop& loop_;
    bool started_ = false;
    // Destroyed in reverse: the service, then the back end, then the worker.
    std::unique_ptr<runtime::WorkerIoExecutor> executor_;
    std::unique_ptr<appfw::ShellBackend> backend_;
    std::unique_ptr<ShellFileDialogs> dialogs_;
};

} // namespace tessera::app::detail
