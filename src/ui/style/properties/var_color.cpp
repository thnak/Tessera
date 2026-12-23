// SPDX-License-Identifier: MIT

#include "tessera/ui/style/color/color.hpp"
#include "var_color.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>

namespace tessera::ui::style::detail {

// The scheme a `light-dark()` in this element resolves against: the element's own computed
// `color-scheme` when it is `light` or `dark`, else the parent's (the property is inherited, so the
// parent's value is already in `style` unless this element overrode it), else light. `normal` and
// `only light`/`only dark` are read for their light/dark half; the `only` prefix only suppresses
// the UA's own scheme switching, which the engine does not do.
ColorContext color_context_for(const ComputedStyle& style, const ComputedStyle* parent) {
    const auto read = [](style::StyleValue value) -> std::optional<bool> {
        if (value == nullptr) {
            return std::nullopt;
        }
        std::string text(*value);
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (text == "dark") {
            return true;
        }
        if (text == "light") {
            return false;
        }
        return std::nullopt;
    };
    const auto read_scheme = [&](const ComputedStyle& source) -> std::optional<bool> {
        const std::string_view keyword = source.typed_keyword(PropertyId::ColorScheme);
        if (!keyword.empty()) {
            if (keyword == "dark") {
                return true;
            }
            if (keyword == "light") {
                return false;
            }
            return std::nullopt;
        }
        return read(source.find(PropertyId::ColorScheme));
    };
    ColorContext context;
    if (const std::optional<bool> own = read_scheme(style)) {
        context.dark = *own;
    } else if (parent != nullptr) {
        if (const std::optional<bool> inherited = read_scheme(*parent)) {
            context.dark = *inherited;
        }
    }
    // `from currentColor` reads the element's own resolved `color` (CSS Color 5 section 2.1),
    // as an absolute colour rather than the keyword. The cascade has already resolved this
    // element's `color` (it computes before the colour functions), and `find` falls back to the
    // registry initial (`black`) when nothing was declared, so there is always a value — except
    // `color: oklch(from currentColor ...)` itself, whose own value is still the relative call:
    // that is the CSS self-reference, which reads the *inherited* colour instead.
    static thread_local ColorRgba current_storage;
    // A prepared typed colour needs no text parse; a var()/colour-function/current-color value
    // remains a raw hole and falls back to the text path below.
    if (const auto typed = style.typed_color(style::PropertyId::Color)) {
        current_storage = *typed;
        context.current_color = &current_storage;
        return context;
    }
    if (const std::string_view keyword = style.typed_keyword(PropertyId::Color);
        keyword.empty() || keyword == "currentcolor") {
        if (const style::StyleValue text = style.find(PropertyId::Color)) {
            const ColorParseResult parsed = parse_color(*text, context);
            if (parsed.ok) {
                current_storage = parsed.color;
                context.current_color = &current_storage;
                return context;
            }
        }
        if (parent != nullptr) {
            if (const auto typed = parent->typed_color(PropertyId::Color)) {
                current_storage = *typed;
                context.current_color = &current_storage;
                return context;
            }
            if (const style::StyleValue inherited = parent->find(PropertyId::Color)) {
                const ColorParseResult parent_color = parse_color(*inherited, context);
                if (parent_color.ok) {
                    current_storage = parent_color.color;
                    context.current_color = &current_storage;
                    return context;
                }
            }
        }
    }
    return context;
}

// Substitutes `light-dark()`/`color-mix()` in every non-custom property. A malformed call is
// invalid at computed-value time, which behaves like `unset`: an inherited property keeps the
// parent's value and everything else is dropped so the initial-value pass applies.
void resolve_color_functions(ComputedStyle& style, const ComputedStyle* parent,
                             const ColorContext& context,
                             std::vector<StyleDiagnostic>* diagnostics) {
    struct Update {
        std::string property;
        std::optional<std::string> value;
        bool modern = false;
    };
    std::vector<Update> updates;
    const auto consider = [&](std::string_view property, std::string_view value) {
        if (property.starts_with("--") || value.find('(') == std::string::npos) {
            return;
        }
        // A CSS-wide keyword (`inherit`, `initial`, ...) is resolved by the cascade's own
        // keyword handling, never by colour substitution: `color: inherit` must not be read
        // as a malformed colour call merely because a sibling pass left it in the delta.
        {
            std::string lowered(value);
            std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const std::string_view trimmed = [&] {
                const std::size_t first = lowered.find_first_not_of(" \t\r\n\f");
                if (first == std::string::npos) {
                    return std::string_view{};
                }
                const std::size_t last = lowered.find_last_not_of(" \t\r\n\f");
                return std::string_view(lowered).substr(first, last - first + 1);
            }();
            if (trimmed == "inherit" || trimmed == "initial" || trimmed == "unset" ||
                trimmed == "revert" || trimmed == "revert-layer" || trimmed == "currentcolor") {
                return;
            }
        }
        std::string resolved(value);
        if (!detail::substitute_color_functions(resolved, context)) {
            if (diagnostics != nullptr) {
                diagnostics->push_back(StyleDiagnostic{
                    StyleDiagnosticKind::UnsupportedValue, 0, std::string(property),
                    "light-dark()/color-mix() or relative colour call is malformed or uses an "
                    "unsupported interpolation space"});
            }
            if (is_inherited_property(property) && parent != nullptr) {
                if (const auto inherited = parent->find(property); inherited != nullptr) {
                    updates.push_back(Update{std::string(property), std::string(*inherited)});
                    return;
                }
            }
            updates.push_back(Update{std::string(property), std::nullopt});
            return;
        }
        if (resolved != value) {
            // `color-mix()` and relative colours are modern; `light-dark()` keeps its branch.
            const bool modern = value.find("color-mix(") != std::string_view::npos ||
                                value.find("(from ") != std::string_view::npos;
            updates.push_back(Update{std::string(property), std::move(resolved), modern});
        }
    };
    for (const auto& [property, value] : style.raw_delta()) {
        consider(property, value);
    }
    // A parsed aggregate (shadows, gradients, layers) keeps its authored text in the aggregate
    // table; a relative colour function inside it is still substituted at computed-value time.
    for (const ComputedValue& typed : style.typed_delta()) {
        if (typed.tag != ValueTag::Ref && typed.tag != ValueTag::InlineRef) {
            continue;
        }
        if (const auto text = style.aggregate_text(typed.id)) {
            consider(property_name(typed.id), *text);
        }
    }
    for (Update& update : updates) {
        if (update.value) {
            // `set` types a concrete colour/aggregate result once, at computed-value time, so the
            // steady read path never parses (ADR-085 slice 7f).
            const PropertyId id = property_id(update.property);
            const bool modern = update.modern;
            style.set(std::move(update.property), std::move(*update.value));
            // The substituted text is `rgb()`; the value stays a modern colour (CSS Color 4).
            if (const auto typed = style.find_typed(id);
                modern && typed &&
                (typed->tag == ValueTag::Color || typed->tag == ValueTag::InlineColor)) {
                ComputedValue retagged = *typed;
                retagged.unit = Unit::ModernColor;
                style.set_typed(id, retagged);
            }
        } else {
            style.erase(update.property);
        }
    }
}

} // namespace tessera::ui::style::detail
