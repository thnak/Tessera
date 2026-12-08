// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/forms/form_types.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::forms::detail {

// Converts the simple regex subset (anchors, literals, `.`, `.*`, `.+`, escaped punctuation) to
// the documented glob; nullopt when the regex needs classes, groups, quantifiers or flags.
std::optional<std::string> regex_to_glob(std::string_view body, std::string_view flags);

// Wraps a matrix rule in a Custom rule that optionally skips empty text and renames the issue.
// Returns `inner` unchanged when no wrapping is requested.
SyncRule wrap_rule(SyncRule inner, bool skip_empty, std::string code, std::string message);

// Custom rule accepting only the listed strings (z.enum / z.literal).
SyncRule one_of_rule(std::vector<std::string> values, bool skip_empty, std::string message);

// True when `text` contains glob metacharacters (`*`, `?`) that cannot be escaped.
bool has_glob_meta(std::string_view text);

} // namespace tessera::ui::forms::detail
