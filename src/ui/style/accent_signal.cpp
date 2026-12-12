// SPDX-License-Identifier: MIT
//
// The engine's `accent-color` signal (stylesheet-v1 section 11, Interaction row). Split out of
// cascade.cpp, which is near its source-size limit.

#include "accent_signal.hpp"
#include "tessera/detail/text_util.hpp"

#include <optional>
#include <string>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::trim;

std::optional<std::string> accent_signal(const ComputedStyle& style) {
    const auto accent = style.find("accent-color");
    if (accent == nullptr) {
        return std::nullopt;
    }
    const std::string lowered = lower(trim(*accent));
    if (lowered.empty() || lowered == "auto") {
        return std::nullopt;
    }
    if (lowered != "currentcolor") {
        return std::string(*accent);
    }
    const auto color = style.find("color");
    if (color != nullptr) {
        const std::string resolved = lower(trim(*color));
        if (!resolved.empty() && resolved != "currentcolor") {
            return std::string(*color);
        }
    }
    return std::string("black"); // the CSS initial `color`, when nothing resolves it
}

} // namespace tessera::ui::style
