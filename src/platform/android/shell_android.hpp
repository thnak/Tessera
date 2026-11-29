// SPDX-License-Identifier: MIT
//
// The Android shell back end (docs/specs/platform-shell-v1.md section 1; issue #1129). One
// capability, `ShellCapability::OpenUrl`: an `ACTION_VIEW` intent for the URL. Clipboard, dialogs
// and drops are not served by this slice, so those `start_*` calls return false and the module
// reports `Unsupported` (the Android clipboard text path lives in `hal::Clipboard`).
//
// **No Android header here.** The back end is pure C++ over an injected `AndroidUrlLauncher`, so
// the refusal floor, the completion-queue delivery and the cancel rules build and are tested on
// every host lane with no NDK and no device. The production launcher is the JNI bridge
// `android/app/src/main/cpp/open_url_bridge.cpp`, which calls `TesseraUrlOpener.open`; it is
// compiled only into the APK's native library.
//
// `startActivity` is a binder call that may be made from any thread, so the launcher runs on the
// injected `IoTaskExecutor` (never the UI thread, ADR-021) and reports whether the OS found a
// handler. Package visibility (Android 11+) does not block `startActivity` for `ACTION_VIEW`, only
// `resolveActivity`, so the launcher does not pre-query and needs no `<queries>` entry.

#pragma once

#include "tessera/appfw/shell_backend.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/io_task_executor.hpp"

#include <functional>
#include <memory>
#include <string>

namespace tessera::appfw {

// Runs on an executor thread. True when the OS accepted the intent (a handler exists). The URL has
// already passed `check_open_url`.
using AndroidUrlLauncher = std::function<bool(const std::string& url)>;

// `launcher` must be set: with none the back end reports `OpenUrl` unsupported instead of
// pretending, so a host build can never claim a capability nothing serves. `executor` and
// `completions` must outlive the returned object.
[[nodiscard]] std::unique_ptr<ShellBackend>
create_android_shell_backend(runtime::IoTaskExecutor& executor,
                             runtime::CompletionQueue& completions, AndroidUrlLauncher launcher);

} // namespace tessera::appfw
