// SPDX-License-Identifier: MIT

// Shared parse and match bounds for complex selectors (issue #1510).
//
// Matching a complex selector recurses once per compound, right-to-left (selector_match.cpp
// `match_at`). A selector with thousands of descendant compounds therefore overflowed the stack:
// a 200 000-compound selector matched against a 200 000-node chain segfaulted, and even a
// 10 000-compound selector took minutes at -O0. A real selector has a handful of compounds, so the
// compound count is capped here. The parser rejects a selector past the cap (so it never reaches
// matching), and the matcher refuses one it is handed anyway -- a crafted stylesheet blob bypasses
// the parser -- so both paths agree. Internal to `src/ui/style`; not part of the public API.

#pragma once

#include <cstddef>

namespace tessera::ui::style {

// 64 is far past any hand-written selector and keeps the matcher's recursion shallow and bounded.
inline constexpr std::size_t kMaxSelectorCompounds = 64;

} // namespace tessera::ui::style
