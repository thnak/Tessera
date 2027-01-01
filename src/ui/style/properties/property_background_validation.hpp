// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/syntax/parser.hpp"

#include <optional>
#include <string_view>
#include <vector>

namespace tessera::ui::style {

// The declaration check for `background-image`, `mask-image`, `background-clip` and the background
// geometry lists: whether to keep the declaration (a diagnostic is appended when it is outside the
// grammar), or nullopt for any other property.
[[nodiscard]] std::optional<bool> validate_background_value(const Declaration& declaration,
                                                            std::string_view property,
                                                            std::string_view value,
                                                            std::vector<StyleDiagnostic>& out);

} // namespace tessera::ui::style
