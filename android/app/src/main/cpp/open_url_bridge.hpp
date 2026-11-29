// SPDX-License-Identifier: MIT
//
// The production `AndroidUrlLauncher` (src/platform/android/shell_android.hpp), issue #1129.

#pragma once

#include <string>

namespace tessera::android_shell {

// Asks the platform to open `url` as an `ACTION_VIEW` intent. Callable from any thread; blocks only
// for the binder call. False when no handler exists or the view has not attached yet.
[[nodiscard]] bool android_open_url(const std::string& url);

} // namespace tessera::android_shell
