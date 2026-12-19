// SPDX-License-Identifier: MIT
//
// Text adapters for typed box/text-shadow interpolation (ADR-085 slice 7): the grammar is the
// style library's `parse_box_shadow_list`/`parse_text_shadow_list`, the blend and formatting live
// in `paint_typed.cpp`, and the string overloads parse once and delegate for untyped holes and
// tests.

#include "animation_paint_values.hpp"
#include "shadow_interpolation.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/ui/style/values/aggregate_parse.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::animation {
namespace {

using tessera::detail::lower;
using tessera::detail::trim;

template<typename List, typename Parse>
std::optional<List> parse_with(std::string_view text, Parse parse) {
    const std::string_view trimmed = trim(text);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    if (lower(trimmed) == "none") {
        return List{};
    }
    return parse(trimmed);
}
} // namespace

bool interpolate_box_shadow_into(std::string& out, std::string_view from, std::string_view to,
                                 double t) {
    const auto lhs = parse_with<style::BoxShadowListValue>(
        from, [](std::string_view text) { return style::parse_box_shadow_list(text); });
    const auto rhs = parse_with<style::BoxShadowListValue>(
        to, [](std::string_view text) { return style::parse_box_shadow_list(text); });
    if (!lhs || !rhs) {
        return false;
    }
    const auto mixed = interpolate_box_shadow_typed(*lhs, *rhs, t);
    if (!mixed) {
        return false;
    }
    format_box_shadow_typed_into(out, *mixed);
    return true;
}

bool interpolate_text_shadow_into(std::string& out, std::string_view from, std::string_view to,
                                  double t) {
    const auto lhs = parse_with<style::TextShadowListValue>(
        from, [](std::string_view text) { return style::parse_text_shadow_list(text); });
    const auto rhs = parse_with<style::TextShadowListValue>(
        to, [](std::string_view text) { return style::parse_text_shadow_list(text); });
    if (!lhs || !rhs) {
        return false;
    }
    const auto mixed = interpolate_text_shadow_typed(*lhs, *rhs, t);
    if (!mixed) {
        return false;
    }
    format_text_shadow_typed_into(out, *mixed);
    return true;
}

std::optional<std::string> interpolate_box_shadow(std::string_view from, std::string_view to,
                                                  double t) {
    std::string result;
    if (!interpolate_box_shadow_into(result, from, to, t)) {
        return std::nullopt;
    }
    return result;
}

std::optional<std::string> interpolate_text_shadow(std::string_view from, std::string_view to,
                                                   double t) {
    std::string result;
    if (!interpolate_text_shadow_into(result, from, to, t)) {
        return std::nullopt;
    }
    return result;
}

} // namespace tessera::ui::animation
