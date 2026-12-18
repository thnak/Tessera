// SPDX-License-Identifier: MIT
//
// The small platform-facing pieces `main.cpp` uses: the trace clock and the platform shell back end
// selection (Win32 or Linux). Keeping them here lets the entry point stay inside the source-size
// limit and keeps the `#if` for the back end in one place.

#pragma once

#include "tessera/appfw/shell_backend.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/io_task_executor.hpp"

#include <memory>

namespace tessera::hal {
class Platform;
}

namespace notes {

// Trace timestamps start near zero so the Perfetto timeline is the session, not uptime.
class TraceClock final : public tessera::runtime::Clock {
  public:
    TraceClock();
    [[nodiscard]] double now_seconds() const override;

  private:
    double origin_ = 0.0;
};

// The platform file-dialog/clipboard back end for this target (Win32 or Linux). An unsupported
// target gets a back end that claims no capability, so the picker reports Unsupported instead of
// failing to build.
[[nodiscard]] std::unique_ptr<tessera::appfw::ShellBackend>
create_shell_backend(tessera::hal::Platform& platform, tessera::runtime::IoTaskExecutor& executor,
                     tessera::runtime::CompletionQueue& completions);

} // namespace notes
