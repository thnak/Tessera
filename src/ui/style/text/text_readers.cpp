// SPDX-License-Identifier: MIT

#include "tessera/ui/style/text/text_readers.hpp"

namespace tessera::ui::style {

MediaQueryParseResult media_query_list_from_text(std::string_view text) {
    return parse_media_query_list(text);
}

std::optional<ListStyleType> list_style_type_from_text(std::string_view text) {
    return parse_list_style_type(text);
}

std::optional<ListStyleImage> list_style_image_from_text(std::string_view text) {
    return parse_list_style_image(text);
}

} // namespace tessera::ui::style
