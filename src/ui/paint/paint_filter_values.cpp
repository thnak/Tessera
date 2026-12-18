// SPDX-License-Identifier: MIT
//
// Filter list readers split out of paint_properties.cpp (source-size budget).

#include "paint_properties.hpp"

#include <optional>
#include <string_view>

namespace tessera::ui::paint::detail {

std::optional<style::BackdropFilter> backdrop_filter_value(const style::ComputedStyle& style) {
    if (!parsed_paint_style(style).has_backdrop_filter) {
        return std::nullopt;
    }
    if (const auto* overlay = style.paint_overlay();
        overlay != nullptr && overlay->backdrop_filter.has_value()) {
        return overlay->backdrop_filter->none()
                   ? std::nullopt
                   : std::optional<style::BackdropFilter>{*overlay->backdrop_filter};
    }
    const auto read = [&style](style::PropertyId id) -> std::optional<style::BackdropFilter> {
        if (const auto* aggregate = style.aggregate(id)) {
            if (const auto* typed = std::get_if<style::BackdropFilter>(aggregate)) {
                if (!typed->none()) {
                    return *typed;
                }
            }
            return std::nullopt;
        }
        const auto text = style.keyword_or_raw(id);
        if (text == nullptr) {
            return std::nullopt;
        }
        const style::BackdropFilterParseResult parsed = style::parse_backdrop_filter(*text);
        // The registry drops an unsupported declaration before the cascade, so an unparseable
        // computed value can only come from a hand-built style; paint treats it as `none`.
        if (!parsed.ok() || parsed.filter.none()) {
            return std::nullopt;
        }
        return parsed.filter;
    };
    if (auto parsed = read(style::PropertyId::BackdropFilter)) {
        return parsed;
    }
    return read(style::PropertyId::WebkitBackdropFilter);
}

std::optional<style::Filter> filter_value(const style::ComputedStyle& style) {
    if (!parsed_paint_style(style).has_filter) {
        return std::nullopt;
    }
    if (const auto* overlay = style.paint_overlay();
        overlay != nullptr && overlay->filter.has_value()) {
        return overlay->filter->none() ? std::nullopt
                                       : std::optional<style::Filter>{*overlay->filter};
    }
    if (const auto* aggregate = style.aggregate(style::PropertyId::Filter)) {
        if (const auto* typed = std::get_if<style::Filter>(aggregate)) {
            if (!typed->none()) {
                return *typed;
            }
        }
        return std::nullopt;
    }
    const auto text = style.keyword_or_raw(style::PropertyId::Filter);
    if (text == nullptr) {
        return std::nullopt;
    }
    const style::FilterParseResult parsed = style::parse_filter(*text);
    if (!parsed.ok() || parsed.filter.none()) {
        return std::nullopt;
    }
    return parsed.filter;
}

} // namespace tessera::ui::paint::detail
