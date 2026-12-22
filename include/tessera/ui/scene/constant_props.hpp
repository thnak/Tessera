// SPDX-License-Identifier: MIT

#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui {

// The constant props a generated component gives its child instances (ADR-149): one call per prop,
// made once before the child is built. Out of line on purpose, because the generated code repeats
// the call for every constant and the string assignment would otherwise be inlined at each of them.
void assign_constant(std::string& target, std::string_view value);
void assign_constant(std::vector<std::string>& target, std::span<const std::string_view> values);

} // namespace tessera::ui
