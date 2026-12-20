// SPDX-License-Identifier: MIT

#pragma once

// Typed inline style lowering for the codegen CLI (ADR-085 slice 6). The codegen library links
// only the IR (layering rule), so this header owns the style-engine side of the callback seam
// `InlineStyleResolver`: it validates an inline declaration against the canonical property
// registry and typed parser at generation time, and maps a dynamic declaration's property name to
// a `PropertyId` enumerator. Header-only so the CLI and the codegen tests can include it without
// adding a compiled source.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli {

namespace style = ::tessera::ui::style;

namespace inline_style_detail {

inline std::string lower_ascii(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

inline bool contains_deferred_call(std::string_view lowered) {
    return lowered.find("var(") != std::string_view::npos ||
           lowered.find("env(") != std::string_view::npos ||
           lowered.find("calc(") != std::string_view::npos ||
           lowered.find("min(") != std::string_view::npos ||
           lowered.find("max(") != std::string_view::npos ||
           lowered.find("clamp(") != std::string_view::npos ||
           lowered.find("light-dark(") != std::string_view::npos ||
           lowered.find("color-mix(") != std::string_view::npos ||
           lowered.find("url(") != std::string_view::npos ||
           lowered.find("attr(") != std::string_view::npos;
}

// A relative length/flex unit is a hole for the typed scalar parser and valid CSS: keep it on the
// text path rather than failing generation.
inline bool has_relative_unit(std::string_view text) {
    const std::string lowered = lower_ascii(text);
    for (std::size_t i = 0; i < lowered.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(lowered[i])) == 0) {
            continue;
        }
        std::size_t end = i + 1;
        while (
            end < lowered.size() &&
            (std::isdigit(static_cast<unsigned char>(lowered[end])) != 0 || lowered[end] == '.')) {
            ++end;
        }
        const std::size_t unit_start = end;
        while (end < lowered.size() &&
               std::isalpha(static_cast<unsigned char>(lowered[end])) != 0) {
            ++end;
        }
        const std::string_view unit(lowered.data() + unit_start, end - unit_start);
        if (unit == "em" || unit == "rem" || unit == "ex" || unit == "ch" || unit == "cap" ||
            unit == "ic" || unit == "lh" || unit == "rlh" || unit == "vw" || unit == "vh" ||
            unit == "vi" || unit == "vb" || unit == "vmin" || unit == "vmax" || unit == "svw" ||
            unit == "svh" || unit == "lvh" || unit == "lvw" || unit == "dvw" || unit == "dvh" ||
            unit == "cqw" || unit == "cqh" || unit == "cqi" || unit == "cqb" || unit == "cqmin" ||
            unit == "cqmax" || unit == "fr") {
            return true;
        }
    }
    return false;
}

// Open-ended property grammars (ADR-085 section 7): a string/comma/URL token stream stays on the
// text path instead of being judged by the scalar parser.
inline bool open_ended_property(std::string_view property) {
    return property == "font-family" || property == "content" || property == "animation-name" ||
           property == "transition-property" || property == "grid-template-columns" ||
           property == "grid-template-rows" || property == "grid-template-areas" ||
           property == "list-style-type" || property == "list-style-image" ||
           property == "cursor" || property == "font-variant-alternates";
}

inline std::string cpp_float(float value) {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    std::string text(buffer, result.ptr);
    if (text.find('.') == std::string::npos && text.find('e') == std::string::npos &&
        text.find('E') == std::string::npos) {
        text += ".0";
    }
    text += 'f';
    return text;
}

// The C++ expression for a self-contained scalar value, or empty when the value is table-backed
// (keyword, colour, aggregate) and stays on the text setter.
inline std::string value_expression(const style::ComputedValue& value) {
    constexpr std::string_view kPrefix = "tessera::ui::style::ComputedValue::";
    switch (value.tag) {
    case style::ValueTag::Number:
        return std::string(kPrefix) + "number(" + cpp_float(value.as_float()) + ")";
    case style::ValueTag::Integer:
        return std::string(kPrefix) + "integer(" +
               std::to_string(static_cast<std::int32_t>(value.payload)) + ")";
    case style::ValueTag::Length:
        if (value.unit != style::Unit::Px) {
            return {};
        }
        return std::string(kPrefix) + "px(" + cpp_float(value.as_float()) + ")";
    case style::ValueTag::Percent:
        return std::string(kPrefix) + "percent(" + cpp_float(value.as_float()) + ")";
    case style::ValueTag::Time:
        if (value.unit == style::Unit::Millis) {
            return std::string(kPrefix) + "millis(" + cpp_float(value.as_float()) + ")";
        }
        return std::string(kPrefix) + "seconds(" + cpp_float(value.as_float()) + ")";
    case style::ValueTag::Angle:
        if (value.unit != style::Unit::Deg) {
            return {};
        }
        return std::string(kPrefix) + "deg(" + cpp_float(value.as_float()) + ")";
    case style::ValueTag::None:
    case style::ValueTag::Keyword:
    case style::ValueTag::Color:
    case style::ValueTag::Ref:
    case style::ValueTag::Symbol:
    case style::ValueTag::InlineKeyword:
    case style::ValueTag::InlineColor:
    case style::ValueTag::InlineRef:
        return {};
    }
    return {};
}

} // namespace inline_style_detail

// Holds a `PropertyRegistry` and the resolver record pointing at itself. One instance lives for
// the duration of a `generate()` call (and is safe to share across concurrent calls because the
// registry is read-only after construction).
class DefaultInlineStyleResolver {
public:
    DefaultInlineStyleResolver()
        : resolver_{this, &resolve_static, &resolve_property} {}

    [[nodiscard]] const InlineStyleResolver* resolver() const noexcept {
        return &resolver_;
    }

private:
    static InlineStyleResolution resolve_property(void* context, std::string_view property,
                                                  std::string& property_id, std::string& error) {
        const auto& self = *static_cast<DefaultInlineStyleResolver*>(context);
        if (property.empty()) {
            error = "empty property name";
            return InlineStyleResolution::Error;
        }
        if (property.starts_with("--")) {
            return InlineStyleResolution::Fallback;
        }
        const std::string normalized = style::normalize_property(property);
        if (normalized.starts_with("-webkit-")) {
            // `expand()` folds the prefixed aliases to their canonical longhand; a text-name
            // setter keeps that path.
            return InlineStyleResolution::Fallback;
        }
        if (self.registry_.find(normalized) != nullptr) {
            const style::PropertyId id = style::property_id(normalized);
            if (id != style::PropertyId::Count) {
                property_id = std::string(style::property_enum_name(id));
                if (!property_id.empty()) {
                    return InlineStyleResolution::Resolved;
                }
            }
            return InlineStyleResolution::Fallback;
        }
        // A shorthand (or `all`) is expanded at the style pass into several longhands; the typed
        // setter takes one longhand, so the text-name setter stays for dynamic shorthands.
        if (self.registry_.longhands(normalized) != nullptr || normalized == "all") {
            return InlineStyleResolution::Fallback;
        }
        error = "unknown property `" + normalized + "`";
        return InlineStyleResolution::Error;
    }

    static InlineStyleResolution resolve_static(void* context, std::string_view property,
                                                std::string_view value,
                                                std::vector<TypedInlineStyle>& out,
                                                std::string& error) {
        const auto& self = *static_cast<DefaultInlineStyleResolver*>(context);
        if (property.starts_with("--")) {
            return InlineStyleResolution::Fallback;
        }
        const std::string normalized = style::normalize_property(property);
        style::Declaration declaration{normalized, std::string(value), false, 0};
        const style::PropertyExpansionResult expanded = self.registry_.expand(declaration);
        if (!expanded.diagnostics.empty()) {
            const style::StyleDiagnostic& diagnostic = expanded.diagnostics.front();
            error = diagnostic.kind == style::StyleDiagnosticKind::UnsupportedProperty
                        ? "unknown property `" + normalized + "`"
                        : "`" + normalized + "`: " + diagnostic.message;
            return InlineStyleResolution::Error;
        }
        if (expanded.declarations.empty()) {
            error = "unknown property `" + normalized + "`";
            return InlineStyleResolution::Error;
        }
        const std::string lowered = inline_style_detail::lower_ascii(value);
        const bool open_ended = inline_style_detail::open_ended_property(normalized);
        style::TypedTables tables;
        std::vector<TypedInlineStyle> entries;
        entries.reserve(expanded.declarations.size());
        for (const style::Declaration& longhand : expanded.declarations) {
            const style::PropertyId id = style::property_id(longhand.property);
            if (id == style::PropertyId::Count) {
                return InlineStyleResolution::Fallback;
            }
            const std::optional<style::ComputedValue> parsed =
                style::parse_typed_value(id, longhand.value, tables);
            if (!parsed) {
                // `view-transition-name` is a free `<custom-ident>` the typed tables keep as raw
                // text (ADR-139): the typed setter takes the literal and stores it as written.
                if (id == style::PropertyId::ViewTransitionName &&
                    !inline_style_detail::contains_deferred_call(lowered)) {
                    entries.push_back(TypedInlineStyle{std::string(style::property_enum_name(id)),
                                                       longhand.value, true});
                    continue;
                }
                if (inline_style_detail::contains_deferred_call(lowered) ||
                    inline_style_detail::has_relative_unit(longhand.value) || open_ended ||
                    longhand.value.find('"') != std::string::npos ||
                    longhand.value.find('\'') != std::string::npos ||
                    longhand.value.find(',') != std::string::npos) {
                    return InlineStyleResolution::Fallback;
                }
                error = "invalid value `" + longhand.value + "` for property `" +
                        longhand.property + "`";
                return InlineStyleResolution::Error;
            }
            if (parsed->tag == style::ValueTag::None || open_ended) {
                return InlineStyleResolution::Fallback;
            }
            if (parsed->tag == style::ValueTag::Keyword || parsed->tag == style::ValueTag::Color ||
                parsed->tag == style::ValueTag::Ref) {
                // Table-backed values now have self-contained inline forms (ADR-085 slice 7b):
                // emit the typed property setter with the literal text, parsed once at the call.
                entries.push_back(TypedInlineStyle{std::string(style::property_enum_name(id)),
                                                   longhand.value, true});
                continue;
            }
            std::string expression = inline_style_detail::value_expression(*parsed);
            if (expression.empty()) {
                return InlineStyleResolution::Fallback;
            }
            entries.push_back(TypedInlineStyle{std::string(style::property_enum_name(id)),
                                               std::move(expression)});
        }
        out = std::move(entries);
        return InlineStyleResolution::Resolved;
    }

    style::PropertyRegistry registry_;
    InlineStyleResolver resolver_;
};

// Runs codegen with the CLI typed inline-style resolver installed for the duration of the call.
// Keeping the resolver alive inside this helper leaves regenerate.cpp unchanged in size.
inline CodegenResult generate_typed(const ir::IrModule& module,
                                    std::span<const StylesheetEmbed> embeds = {},
                                    std::optional<EmbeddedTheme> theme = std::nullopt,
                                    bool line_directives = false,
                                    std::string_view image_target = {},
                                    std::span<const CustomElementSchema> custom_elements = {},
                                    bool data_driven_template = false) {
    const DefaultInlineStyleResolver resolver;
    CodegenOptions options;
    options.line_directives = line_directives;
    options.inline_style_resolver = resolver.resolver();
    options.image_target = std::string(image_target);
    options.custom_elements.assign(custom_elements.begin(), custom_elements.end());
    options.data_driven_template = data_driven_template;
    return generate(module, embeds, theme, options);
}

} // namespace tessera::compiler::codegen::cli
