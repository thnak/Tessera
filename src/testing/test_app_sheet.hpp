// SPDX-License-Identifier: MIT
//
// Internal to `tessera_testing`: the stylesheet `TestApp` hands its host.
#pragma once

#include "tessera/testing/test_app.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

namespace tessera::testing {

// The sheet resolved against the configured window, so a viewport `@media` rule answers for it on
// the very first frame (a default context would say 1280x720 and a narrow rule would never apply).
[[nodiscard]] ui::style::CompiledStyleSheet compile_for_window(const TestApp::Config& config);

} // namespace tessera::testing
