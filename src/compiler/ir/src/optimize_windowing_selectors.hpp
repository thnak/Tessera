// SPDX-License-Identifier: MIT

// ADR-087 amendment 1: which selectors of a stylesheet can see the position of a row among its
// siblings, so a list whose rows they may match must not be windowed (a window realizes only some
// siblings, so `:nth-child` or `+` would evaluate over the wrong set). A scan of the CSS text, not
// a parse: it only has to be conservative, never exact.

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::ir::optimize::internal {

// One compound selector (`.row.odd`) that depends on siblings or on descendants existing: it
// carries a structural pseudo-class or `:has`, or it sits beside a `+`/`~` combinator, or it is
// inside a `:has()` argument.
struct SiblingSensitive {
    std::vector<std::string> classes; // the `.class` names the compound requires (may be empty)
    std::string selector;             // the whole complex selector, for the diagnostic
};

[[nodiscard]] std::vector<SiblingSensitive> sibling_sensitive_selectors(std::string_view css);

} // namespace tessera::compiler::ir::optimize::internal
