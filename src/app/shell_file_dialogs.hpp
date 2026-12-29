// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/appfw/shell.hpp"
#include "tessera/ui/behavior/file_dialog_host.hpp"

namespace tessera::app::detail {

// `useFileDialog` over the shell module (platform-shell-v1.md section 5): the dialog runs on the
// back end's executor and answers through the completion queue, with the service's path rules
// applied.
class ShellFileDialogs final : public ui::behavior::FileDialogHost {
public:
    using Wake = void (*)(void* context);

    // `backend` and `completions` must outlive this object. `wake` runs after each answer, so the
    // window draws what the callbacks changed.
    ShellFileDialogs(appfw::ShellBackend& backend, runtime::CompletionQueue& completions,
                     Wake wake = nullptr, void* wake_context = nullptr);

    bool open(ui::behavior::FileDialogRequest request, Done done) override;

private:
    appfw::ShellService shell_;
    Wake wake_;
    void* wake_context_;
};

} // namespace tessera::app::detail
