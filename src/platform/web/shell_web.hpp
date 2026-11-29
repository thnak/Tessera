// SPDX-License-Identifier: MIT
//
// The Wasm shell back end (docs/specs/platform-shell-v1.md section 1; issue #1123). It claims
// `ShellCapability::OpenUrl` only: the page opens the URL in a new browsing context with
// `window.open(url, '_blank', 'noopener,noreferrer')`, so the opened page gets no `window.opener`
// and no referrer. `window.open` returns at once, so there is no executor: the call runs on the UI
// thread and the completion is posted.
//
// The opener is injected so the pure C++ logic (the refusal floor, the posted completion, the
// declined-popup report) is tested natively. Under Emscripten the default opener is the
// `tessera_js_open_url` import in `host/library_tessera_web.js`; `window.open` with
// `noopener` returns null whether or not a popup blocker acted, so the import reports acceptance.

#pragma once

#include "tessera/appfw/shell_backend.hpp"
#include "tessera/runtime/async.hpp"

#include <functional>
#include <memory>
#include <string>

namespace tessera::appfw {

// True when the browser opened a window for the URL.
using WebUrlOpener = std::function<bool(const std::string& url)>;

// Empty `opener` selects the JS import under Emscripten and a refusing opener elsewhere.
[[nodiscard]] std::unique_ptr<ShellBackend>
create_web_shell_backend(runtime::CompletionQueue& completions, WebUrlOpener opener = {});

} // namespace tessera::appfw
