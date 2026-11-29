// SPDX-License-Identifier: MIT
//
// The Linux shell back end (docs/specs/platform-shell-v1.md section 1; issue #1123). This slice
// claims one capability, `ShellCapability::OpenUrl`: it hands a URL to the desktop's handler.
// Clipboard, dialogs and drops are not served yet, so those `start_*` calls return false and the
// module reports `Unsupported`.
//
// Private to the platform directory, like `shell_win32.hpp`; the public seam is
// `tessera/appfw/shell_backend.hpp`.
//
// **How a URL is opened.** The default launcher runs `xdg-open` with the URL as one argv element
// (no shell, so no quoting to get wrong). `xdg-open` itself prefers the desktop's portal
// (`org.freedesktop.portal.OpenURI`) inside a sandbox, so a Flatpak or Snap app reaches the portal
// without this code linking D-Bus. When `xdg-open` is absent the launcher calls the portal itself
// (`portal_open_uri.hpp`). The wait runs on the injected `IoTaskExecutor`, never on the UI thread,
// and is bounded: a handler that has not returned within the budget is killed and reaped, because
// ADR-021 forbids a detached task and an unbounded wait would pin a worker.

#pragma once

#include "tessera/appfw/shell_backend.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/io_task_executor.hpp"

#include <functional>
#include <memory>
#include <string>

namespace tessera::appfw {

// Runs on an executor thread. True when the handler accepted the URL. Injectable so the contract
// tests never spawn a process.
using LinuxUrlLauncher = std::function<bool(const std::string& url)>;

// The production launcher: `xdg-open <url>`, waited on for at most `timeout_ms`. Defined for
// every POSIX build so the process handling is testable with a stand-in program.
[[nodiscard]] bool linux_spawn_open_url(const char* program, const std::string& url,
                                        int timeout_ms);

// The production default: `xdg-open` when it is on `path_list`, else the portal's `OpenURI` over
// D-Bus (a minimal sandbox has the portal but no `xdg-open`; issue #1129). Chosen once per call,
// so a PATH that changes between launches is honoured.
[[nodiscard]] bool linux_default_open_url(const std::string& url, const char* path_list,
                                          int timeout_ms);

// `launcher` empty selects `linux_default_open_url`. `executor` and `completions` must outlive the
// returned object.
[[nodiscard]] std::unique_ptr<ShellBackend>
create_linux_shell_backend(runtime::IoTaskExecutor& executor, runtime::CompletionQueue& completions,
                           LinuxUrlLauncher launcher = {});

} // namespace tessera::appfw
