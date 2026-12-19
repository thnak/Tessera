// SPDX-License-Identifier: MIT
//
// Filter list readers split out of paint_properties.cpp (source-size budget).

#include "paint_properties.hpp"
#include "tessera/foundation/value/backdrop_filter.hpp"
#include "tessera/foundation/value/filter_value.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/value_codec.hpp"

#include <optional>
#include <string_view>
#include <variant>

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
        const auto parsed =
            style::aggregate_value_from_text(style::AggregateKind::BackdropFilter, *text);
        // The registry drops an unsupported declaration before the cascade, so an unparseable
        // computed value can only come from a hand-built style; paint treats it as `none`.
        if (!parsed) {
            return std::nullopt;
        }
        if (const auto* typed = std::get_if<style::BackdropFilter>(&*parsed)) {
            if (!typed->none()) {
                return *typed;
            }
        }
        return std::nullopt;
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
    const auto parsed = style::aggregate_value_from_text(style::AggregateKind::Filter, *text);
    if (!parsed) {
        return std::nullopt;
    }
    if (const auto* typed = std::get_if<style::Filter>(&*parsed)) {
        if (!typed->none()) {
            return *typed;
        }
    }
    return std::nullopt;
}

} // namespace tessera::ui::paint::detail
