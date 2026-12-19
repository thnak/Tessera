// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <string_view>

namespace tessera::ui::style {

// `@scope (<start>) [to (<end>)]` (issue #622): fills `region` from the prelude, or returns false
// when the prelude is not that form (an empty prelude is accepted and leaves `region.start` empty:
// the prelude-less `@scope { }` of an attached sheet), so the caller can drop the block with a
// diagnostic instead of applying it unscoped. Split from `prepared_stylesheet.cpp` to hold the file
// size limit.
[[nodiscard]] bool parse_scope_prelude(std::string_view prelude, ScopeRegion& region);

} // namespace tessera::ui::style
