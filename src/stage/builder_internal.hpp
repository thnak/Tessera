// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/stage/builder.hpp"

#include <string>
#include <string_view>

namespace tessera::stage {

// Empty when `v` is a valid value for `spec`, otherwise why not. Pure; shared by the builder walk.
[[nodiscard]] std::string prop_value_problem(const PropSpec& spec, const PropValue& v);

[[nodiscard]] bool blank(std::string_view s) noexcept;

} // namespace tessera::stage
