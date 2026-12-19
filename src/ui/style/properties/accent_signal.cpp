// SPDX-License-Identifier: MIT
//
// The engine's `accent-color` signal (stylesheet-v1 section 11, Interaction row). Split out of
// cascade.cpp, which is near its source-size limit. Typed readers first (ADR-085 slice 7e): the
// signal is computed for every node, so it must not derive the text view of a typed colour.

#include "accent_signal.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/color_value.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::trim;

std::optional<std::string> accent_signal(const ComputedStyle& style) {
    const auto declared = [&]() -> std::string {
        if (const auto color = style.typed_color(PropertyId::AccentColor)) {
            return format_color(*color);
        }
        const std::string_view keyword = style.typed_keyword(PropertyId::AccentColor);
        if (!keyword.empty()) {
            return std::string(keyword);
        }
        const auto raw = style.find(PropertyId::AccentColor);
        return raw != nullptr ? std::string(*raw) : std::string{};
    }();
    const std::string lowered = lower(trim(declared));
    if (lowered.empty() || lowered == "auto") {
        return std::nullopt;
    }
    if (lowered != "currentcolor") {
        return declared;
    }
    if (const auto color = style.typed_color(PropertyId::Color)) {
        return format_color(*color);
    }
    const std::string_view keyword = style.typed_keyword(PropertyId::Color);
    if (!keyword.empty()) {
        return keyword == "currentcolor" ? std::string("black") : std::string(keyword);
    }
    const auto color = style.find(PropertyId::Color);
    if (color != nullptr) {
        const std::string resolved = lower(trim(*color));
        if (!resolved.empty() && resolved != "currentcolor") {
            return std::string(*color);
        }
    }
    return std::string("black"); // the CSS initial `color`, when nothing resolves it
}

} // namespace tessera::ui::style
