// SPDX-License-Identifier: MIT

// Private to the HAL: each platform constructs its native clipboard once and lends it through
// `Platform::clipboard()` (ADR-142 landing 5). The public clipboard header no longer exposes a
// free factory, so callers cannot create a second process clipboard.

#pragma once

#include "tessera/hal/clipboard.hpp"

#include <memory>

namespace tessera::hal::detail {

[[nodiscard]] std::unique_ptr<Clipboard> create_platform_clipboard();

} // namespace tessera::hal::detail
