// SPDX-License-Identifier: MIT

#include "tessera/ui/scene/constant_props.hpp"

namespace tessera::ui {

void assign_constant(std::string& target, std::string_view value) {
    target.assign(value);
}

void assign_constant(std::vector<std::string>& target, std::span<const std::string_view> values) {
    target.assign(values.begin(), values.end());
}

} // namespace tessera::ui
