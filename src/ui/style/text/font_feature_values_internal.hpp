// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include <string_view>

namespace tessera::ui::style::detail {

// The family and feature-name spellings a font-feature-values table keys its entries by; shared by
// the table and by the at-rule parser (which is in its own file so a reader of the table does not
// link the stylesheet parser).
std::string normalize_family(std::string_view text);
std::string normalize_name(std::string_view text);

} // namespace tessera::ui::style::detail
