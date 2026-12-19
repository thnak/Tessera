// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/values/outline_parse.hpp"

#include <string_view>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::trim;

bool is_outline_color(std::string_view text) {
    const std::string_view token = trim(text);
    return lower(token) == "currentcolor" || parse_color(token).ok;
}

} // namespace tessera::ui::style
