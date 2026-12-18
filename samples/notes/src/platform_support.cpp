// SPDX-License-Identifier: MIT

#include "platform_support.hpp"

#include "tessera/hal/platform.hpp"
#include "tessera/hal/timer/steady_time.hpp"

#if defined(_WIN32)
#include "shell_win32.hpp"
#elif defined(__linux__)
#include "shell_linux.hpp"
#else
#include "tessera/appfw/shell_backend.hpp"

#include <string_view>
#endif

namespace notes {

TraceClock::TraceClock() : origin_(tessera::hal::steady_now_seconds()) {}

double TraceClock::now_seconds() const {
    const double seconds = tessera::hal::steady_now_seconds() - origin_;
    return seconds > 0.0 ? seconds : 0.0;
}

std::unique_ptr<tessera::appfw::ShellBackend>
create_shell_backend(tessera::hal::Platform& platform, tessera::runtime::IoTaskExecutor& executor,
                     tessera::runtime::CompletionQueue& completions) {
#if defined(_WIN32)
    return tessera::appfw::create_win32_shell_backend(platform, executor, completions);
#elif defined(__linux__)
    (void)platform;
    return tessera::appfw::create_linux_shell_backend(executor, completions);
#else
    (void)platform;
    class UnsupportedShellBackend final : public tessera::appfw::ShellBackend {
      public:
        [[nodiscard]] tessera::appfw::ShellBackendCapabilities capabilities() const override {
            return {};
        }
        [[nodiscard]] std::string_view name() const noexcept override { return "unsupported"; }
        bool start_clipboard_read(tessera::runtime::CancellationToken,
                                  ClipboardReadCompletion) override {
            return false;
        }
        bool start_clipboard_write(tessera::appfw::ClipboardContent,
                                   tessera::runtime::CancellationToken,
                                   ClipboardWriteCompletion) override {
            return false;
        }
        bool start_dialog(tessera::appfw::DialogRequest, tessera::runtime::CancellationToken,
                          DialogCompletion) override {
            return false;
        }
        bool start_drop(tessera::appfw::DropRequest, tessera::runtime::CancellationToken,
                        DropCompletion) override {
            return false;
        }
    };
    (void)executor;
    (void)completions;
    return std::make_unique<UnsupportedShellBackend>();
#endif
}

} // namespace notes
