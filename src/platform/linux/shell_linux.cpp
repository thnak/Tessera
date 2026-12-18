// SPDX-License-Identifier: MIT

#include "portal_file_chooser.hpp"
#include "portal_open_uri.hpp"
#include "shell_linux.hpp"
#include "tessera/appfw/shell_url.hpp"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <memory>
#include <spawn.h>
#include <string_view>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>

extern char** environ;

namespace tessera::appfw {
namespace {

constexpr int kOpenUrlTimeoutMs = 10'000;
// A dialog can stay open while the user browses; five minutes is a bound on a wedged portal, not a
// prompt to hurry. A cancellation still returns within one poll slice.
constexpr int kDialogTimeoutMs = 5 * 60'000;

[[nodiscard]] ShellCapabilities linux_capabilities() noexcept {
    ShellCapabilities capabilities;
    capabilities.supported = shell_capability_bit(ShellCapability::OpenUrl) |
                             shell_capability_bit(ShellCapability::FileOpen) |
                             shell_capability_bit(ShellCapability::FileSave) |
                             shell_capability_bit(ShellCapability::FolderPick);
    capabilities.permissioned = capabilities.supported;
    return capabilities;
}

class LinuxShellBackend final : public ShellBackend {
public:
    LinuxShellBackend(runtime::IoTaskExecutor& executor, runtime::CompletionQueue& completions,
                      LinuxUrlLauncher launcher, LinuxFileChooser chooser)
        : executor_(&executor),
          completions_(&completions),
          launcher_(std::move(launcher)),
          chooser_(std::move(chooser)) {
        if (!launcher_) {
            launcher_ = [](const std::string& url) {
                return linux_default_open_url(url, std::getenv("PATH"), kOpenUrlTimeoutMs);
            };
        }
        if (!chooser_) {
            chooser_ = [](const DialogRequest& request, runtime::CancellationToken token) {
                return portal_choose_file_session(request, token, kDialogTimeoutMs);
            };
        }
    }

    [[nodiscard]] ShellBackendCapabilities capabilities() const override {
        return ShellBackendCapabilities{linux_capabilities()};
    }

    [[nodiscard]] std::string_view name() const noexcept override {
        return "linux";
    }

    bool start_clipboard_read(runtime::CancellationToken, ClipboardReadCompletion) override {
        return false;
    }
    bool start_clipboard_write(ClipboardContent, runtime::CancellationToken,
                               ClipboardWriteCompletion) override {
        return false;
    }
    bool start_dialog(DialogRequest request, runtime::CancellationToken token,
                      DialogCompletion on_done) override {
        if (token.cancelled()) {
            return true; // accepted, then dropped: the contract allows reporting nothing
        }
        auto slot = std::make_shared<DialogResult>();
        runtime::IoTask task;
        task.work = [chooser = chooser_, request = std::move(request), token, slot]() {
            if (token.cancelled()) {
                return;
            }
            *slot = chooser(request, token);
        };
        task.completion = [slot, on_done = std::move(on_done), token,
                           completions = completions_]() {
            if (token.cancelled() || !on_done) {
                return;
            }
            DialogResult result = std::move(*slot);
            completions->post(runtime::CompletionPriority::Visible,
                              [on_done = std::move(on_done), result = std::move(result)]() mutable {
                                  on_done(std::move(result));
                              });
        };
        return executor_->post(std::move(task));
    }
    bool start_drop(DropRequest, runtime::CancellationToken, DropCompletion) override {
        return false;
    }

    bool start_open_url(std::string url, runtime::CancellationToken token,
                        OpenUrlCompletion on_done) override {
        if (token.cancelled()) {
            return true; // accepted, then dropped: the contract allows reporting nothing
        }
        runtime::CompletionQueue* completions = completions_;
        if (check_open_url(url) != UrlRejection::None) {
            // A refusal is still a completion, never an inline call (contract 1).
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
    LinuxUrlLauncher launcher_;
    LinuxFileChooser chooser_;
};

} // namespace

bool linux_spawn_open_url(const char* program, const std::string& url, int timeout_ms) {
    // The URL is one argv element and the scheme floor guarantees it starts with a letter, so it
    // can never be read as an option.
    char* const argv[] = {const_cast<char*>(program), const_cast<char*>(url.c_str()), nullptr};
    pid_t pid = 0;
    if (::posix_spawnp(&pid, program, nullptr, nullptr, argv, environ) != 0) {
        return false;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    int status = 0;
    for (;;) {
        const pid_t waited = ::waitpid(pid, &status, WNOHANG);
        if (waited == pid) {
            return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        }
        if (waited < 0 && errno != EINTR) {
            return false;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            ::kill(pid, SIGKILL);
            while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
            }
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

bool linux_default_open_url(const std::string& url, const char* path_list, int timeout_ms) {
    if (!find_program_in_path("xdg-open", path_list == nullptr ? "" : path_list).empty()) {
        return linux_spawn_open_url("xdg-open", url, timeout_ms);
    }
    return portal_open_uri_session(url, timeout_ms);
}

std::unique_ptr<ShellBackend> create_linux_shell_backend(runtime::IoTaskExecutor& executor,
                                                         runtime::CompletionQueue& completions,
                                                         LinuxUrlLauncher launcher,
                                                         LinuxFileChooser chooser) {
    return std::make_unique<LinuxShellBackend>(executor, completions, std::move(launcher),
                                               std::move(chooser));
}

} // namespace tessera::appfw
