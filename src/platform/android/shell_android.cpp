// SPDX-License-Identifier: MIT

#include "shell_android.hpp"
#include "tessera/appfw/shell_url.hpp"

#include <memory>
#include <string_view>
#include <utility>

namespace tessera::appfw {
namespace {

class AndroidShellBackend final : public ShellBackend {
public:
    AndroidShellBackend(runtime::IoTaskExecutor& executor, runtime::CompletionQueue& completions,
                        AndroidUrlLauncher launcher)
        : executor_(&executor),
          completions_(&completions),
          launcher_(std::move(launcher)) {}

    [[nodiscard]] ShellBackendCapabilities capabilities() const override {
        ShellCapabilities capabilities;
        if (launcher_) {
            capabilities.supported = shell_capability_bit(ShellCapability::OpenUrl);
            capabilities.permissioned = capabilities.supported;
        }
        return ShellBackendCapabilities{capabilities};
    }

    [[nodiscard]] std::string_view name() const noexcept override {
        return "android";
    }

    bool start_clipboard_read(runtime::CancellationToken, ClipboardReadCompletion) override {
        return false;
    }
    bool start_clipboard_write(ClipboardContent, runtime::CancellationToken,
                               ClipboardWriteCompletion) override {
        return false;
    }
    bool start_dialog(DialogRequest, runtime::CancellationToken, DialogCompletion) override {
        return false;
    }
    bool start_drop(DropRequest, runtime::CancellationToken, DropCompletion) override {
        return false;
    }

    bool start_open_url(std::string url, runtime::CancellationToken token,
                        OpenUrlCompletion on_done) override {
        if (!launcher_) {
            return false;
        }
        if (token.cancelled()) {
            return true; // accepted, then dropped: the contract allows reporting nothing
        }
        runtime::CompletionQueue* completions = completions_;
        if (check_open_url(url) != UrlRejection::None) {
            // A refusal is still a completion, never an inline call (contract 1). The floor runs
            // here, before any intent exists, so a hostile string never reaches `Uri.parse`.
            completions->post(runtime::CompletionPriority::Visible,
                              [on_done = std::move(on_done)]() {
                                  if (on_done) {
                                      on_done(false);
                                  }
                              });
            return true;
        }
        auto slot = std::make_shared<bool>(false);
        runtime::IoTask task;
        task.work = [launcher = launcher_, url = std::move(url), token, slot]() {
            if (token.cancelled()) {
                return;
            }
            *slot = launcher(url);
        };
        task.completion = [slot, on_done = std::move(on_done), token, completions]() {
            if (token.cancelled() || !on_done) {
                return;
            }
            const bool ok = *slot;
            completions->post(runtime::CompletionPriority::Visible,
                              [on_done, ok]() { on_done(ok); });
        };
        return executor_->post(std::move(task));
    }

private:
    runtime::IoTaskExecutor* executor_ = nullptr;
    runtime::CompletionQueue* completions_ = nullptr;
    AndroidUrlLauncher launcher_;
};

} // namespace

std::unique_ptr<ShellBackend> create_android_shell_backend(runtime::IoTaskExecutor& executor,
                                                           runtime::CompletionQueue& completions,
                                                           AndroidUrlLauncher launcher) {
    return std::make_unique<AndroidShellBackend>(executor, completions, std::move(launcher));
}

} // namespace tessera::appfw
