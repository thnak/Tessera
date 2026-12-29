// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/syntax/parser.hpp"

#include <vector>

namespace tessera::ui::style::detail {

// Diagnostics for CSS that would otherwise have no effect without saying so.

/// One per rule or at-rule the parser skipped inside a declaration block (CSS nesting).
void diagnose_nesting(const StyleSheet& sheet, std::vector<StyleDiagnostic>& out);

/// One per box length still written as `calc()` after typing: layout reads only constants.
void diagnose_unfolded_math(const std::vector<Declaration>& declarations,
                            std::vector<StyleDiagnostic>& out);

} // namespace tessera::ui::style::detail
