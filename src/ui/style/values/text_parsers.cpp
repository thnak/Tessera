// SPDX-License-Identifier: MIT
//
// Installs the CSS text parsers the readers of a style reach through the boundary readers of
// `value_codec.hpp`. The parsers are here and not in the readers' libraries so that a program
// which never parses text does not link them.

#include "tessera/foundation/value/value_codec.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/values/aggregate_parse.hpp"
#include "tessera/ui/style/values/clip_path_parse.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <atomic>

namespace tessera::ui::style {

void install_text_parsers() noexcept {
    install_aggregate_text_parser([](AggregateKind kind, std::string_view text) {
        return parse_aggregate_value(kind, text);
    });
    install_color_text_parser([](std::string_view text) { return parse_color(text); });
    install_clip_path_text_parser(
        [](std::string_view text) { return parse_clip_path_value(text); });
}

namespace detail {

void ensure_text_parsers_installed() noexcept {
    // Called by every entry point that turns CSS text into a typed value: a value that stays on
    // the raw-text fallback was refused by one of them, so by then the readers can parse it.
    static const bool installed = (install_text_parsers(), true);
    (void)installed;
}

} // namespace detail

} // namespace tessera::ui::style
