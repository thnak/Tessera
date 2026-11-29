// SPDX-License-Identifier: MIT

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

[[nodiscard]] ShellCapabilities linux_capabilities() noexcept {
    ShellCapabilities capabilities;
    capabilities.supported = shell_capability_bit(ShellCapability::OpenUrl);
    capabilities.permissioned = capabilities.supported;
    return capabilities;
}

class LinuxShellBackend final : public ShellBackend {
public:
    LinuxShellBackend(runtime::IoTaskExecutor& executor, runtime::CompletionQueue& completions,
                      LinuxUrlLauncher launcher)
        : executor_(&executor),
          completions_(&completions),
          launcher_(std::move(launcher)) {
        if (!launcher_) {
            launcher_ = [](const std::string& url) {
                return linux_default_open_url(url, std::getenv("PATH"), kOpenUrlTimeoutMs);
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
    bool start_dialog(DialogRequest, runtime::CancellationToken, DialogCompletion) override {
        return false;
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
                                                         LinuxUrlLauncher launcher) {
    return std::make_unique<LinuxShellBackend>(executor, completions, std::move(launcher));
}

} // namespace tessera::appfw
