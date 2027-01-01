// SPDX-License-Identifier: MIT

#include "tessera/ui/style/stylesheet/static_stylesheet.hpp"

#include <cstdio>
#include <cstring>
#include <set>

namespace tessera::ui::style {
namespace {

// A C++ string literal with every byte outside printable ASCII as a three-digit octal escape, so no
// following character can extend an escape and no `??` trigraph can form.
std::string literal(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (c == '?') {
            out += "\\?";
        } else if (byte >= 0x20 && byte < 0x7F) {
            out += c;
        } else {
            char buffer[8];
            std::snprintf(buffer, sizeof buffer, "\\%03o", static_cast<unsigned>(byte));
            out += buffer;
        }
    }
    out += '"';
    return out;
}

std::string number(double value) {
    char buffer[40];
    std::snprintf(buffer, sizeof buffer, "%.17g", value);
    std::string text = buffer;
    if (text.find_first_of(".eEn") == std::string::npos) {
        text += ".0";
    }
    return text;
}

std::string number(float value) {
    char buffer[40];
    std::snprintf(buffer, sizeof buffer, "%.9g", static_cast<double>(value));
    std::string text = buffer;
    if (text.find_first_of(".eEn") == std::string::npos) {
        text += ".0";
    }
    return text + "f";
}

std::string unsigned_text(std::uint64_t value) {
    return std::to_string(value) + "u";
}

std::string range(StaticRange value) {
    return "{" + unsigned_text(value.begin) + ", " + unsigned_text(value.count) + "}";
}

std::string symbol(Symbol value) {
    char buffer[40];
    std::snprintf(buffer, sizeof buffer, "tus::Symbol{0x%08Xu}",
                  static_cast<unsigned>(static_cast<std::uint32_t>(value)));
    return buffer;
}

std::string boolean(bool value) {
    return value ? "true" : "false";
}

std::string typed(const ComputedValue& value) {
    return "{static_cast<tus::PropertyId>(" + unsigned_text(static_cast<unsigned>(value.id)) +
           "), static_cast<tus::ValueTag>(" + unsigned_text(static_cast<unsigned>(value.tag)) +
           "), static_cast<tus::Unit>(" + unsigned_text(static_cast<unsigned>(value.unit)) + "), " +
           unsigned_text(value.payload) + "}";
}

template<class T, class Row>
void array(std::string& out, std::string_view type, std::string_view identifier,
           std::string_view name, const std::vector<T>& rows, Row row) {
    out += "inline constexpr std::array<" + std::string(type) + ", " + std::to_string(rows.size()) +
           "> k" + std::string(identifier) + "_" + std::string(name);
    if (rows.empty()) {
        out += "{};\n";
        return;
    }
    out += " = {{\n";
    for (const T& item : rows) {
        out += "    " + row(item) + ",\n";
    }
    out += "}};\n";
}

} // namespace

std::string write_static_stylesheet_source(const FlatStyleSheet& flat,
                                           std::string_view identifier) {
    std::string out;
    out += "namespace tus = tessera::ui::style;\n";
    out += "// Build-time stylesheet tables (ADR-120, docs/specs/compiled-stylesheet-v1.md section "
           "10).\n";
    const auto arr = [&](std::string_view type, std::string_view name, const auto& rows, auto row) {
        array(out, type, identifier, name, rows, row);
    };
    arr("std::string_view", "layers", flat.layers, [](std::string_view v) { return literal(v); });
    arr("tus::StaticDiagnostic", "diagnostics", flat.diagnostics, [](const StaticDiagnostic& v) {
        return "{" + unsigned_text(v.kind) + ", " + unsigned_text(v.offset) + ", " +
               literal(v.property) + ", " + literal(v.message) + "}";
    });
    arr("tus::StaticDeclaration", "declarations", flat.declarations,
        [](const StaticDeclaration& v) {
            return "{" + literal(v.property) + ", " + literal(v.value) + ", " +
                   unsigned_text(v.offset) + ", " + boolean(v.important) + ", " + typed(v.typed) +
                   "}";
        });
    arr("tus::Symbol", "classes", flat.classes, [](Symbol v) { return symbol(v); });
    arr("tus::StaticAttribute", "attributes", flat.attributes, [](const StaticAttribute& v) {
        return "{" + symbol(v.name) + ", " + literal(v.value) + ", " + unsigned_text(v.op) + ", " +
               boolean(v.case_insensitive) + "}";
    });
    arr("tus::StaticPseudo", "pseudos", flat.pseudos, [](const StaticPseudo& v) {
        return "{" + literal(v.name) + ", " + literal(v.argument) + ", " +
               std::to_string(v.nested) + ", " + boolean(v.pseudo_element) + "}";
    });
    arr("tus::StaticCompound", "compounds", flat.compounds, [](const StaticCompound& v) {
        return "{" + symbol(v.tag) + ", " + symbol(v.id) + ", " + range(v.classes) + ", " +
               range(v.attributes) + ", " + range(v.pseudos) + "}";
    });
    arr("std::uint8_t", "combinators", flat.combinators,
        [](std::uint8_t v) { return unsigned_text(v); });
    arr("tus::StaticComplex", "complexes", flat.complexes, [](const StaticComplex& v) {
        return "{" + range(v.compounds) + ", " + range(v.combinators) + "}";
    });
    arr("tus::StaticRange", "selector_lists", flat.selector_lists,
        [](StaticRange v) { return range(v); });
    arr("tus::StaticMediaCondition", "media_conditions", flat.media_conditions,
        [](const StaticMediaCondition& v) {
            return "{" + literal(v.value) + ", " + literal(v.upper_value) + ", " +
                   unsigned_text(v.feature) + ", " + unsigned_text(v.comparison) + ", " +
                   unsigned_text(v.upper_comparison) + "}";
        });
    arr("tus::StaticMediaQuery", "media_queries", flat.media_queries,
        [](const StaticMediaQuery& v) {
            return "{" + literal(v.type) + ", " + range(v.conditions) + ", " + boolean(v.negated) +
                   "}";
        });
    arr("tus::StaticRange", "media_lists", flat.media_lists,
        [](StaticRange v) { return range(v); });
    arr("tus::StaticContainerCondition", "container_conditions", flat.container_conditions,
        [](const StaticContainerCondition& v) {
            return "{" + number(v.value) + ", " + unsigned_text(v.axis) + ", " +
                   unsigned_text(v.op) + "}";
        });
    arr("tus::StaticContainerQuery", "container_queries", flat.container_queries,
        [](const StaticContainerQuery& v) {
            // The join is written only when it is not the default `and`, so a sheet without `or`/
            // `not` emits the same text as before.
            return "{" + literal(v.name) + ", " + range(v.conditions) +
                   (v.join != 0 ? ", " + unsigned_text(v.join) : std::string()) + "}";
        });
    arr("tus::StaticScope", "scopes", flat.scopes, [](const StaticScope& v) {
        return "{" + std::to_string(v.start) + ", " + std::to_string(v.end) + "}";
    });
    arr("tus::StaticKeyframeStep", "keyframe_steps", flat.keyframe_steps,
        [](const StaticKeyframeStep& v) {
            return "{" + number(v.offset) + ", " + range(v.declarations) + "}";
        });
    arr("std::uint32_t", "refs", flat.refs, [](std::uint32_t v) { return unsigned_text(v); });
    arr("std::string_view", "keywords", flat.keywords,
        [](std::string_view v) { return literal(v); });
    arr("tus::StaticAggregate", "aggregates", flat.aggregates, [](const StaticAggregate& v) {
        return "{" + unsigned_text(v.kind) + ", " + literal(v.text) + "}";
    });
    arr("tus::ColorRgba", "colors", flat.colors, [](const ColorRgba& v) {
        return "{" + number(v.r) + ", " + number(v.g) + ", " + number(v.b) + ", " + number(v.a) +
               "}";
    });
    arr("tus::StaticItem", "items", flat.items, [](const StaticItem& v) {
        return "{" + unsigned_text(v.kind) + ", " + range(v.media) + ", " +
               std::to_string(v.selectors) + ", " + range(v.declarations) + ", " +
               unsigned_text(v.layer) + ", " + range(v.containers) + ", " + range(v.scopes) + ", " +
               range(v.layer_refs) + ", " + std::to_string(v.container) + ", " +
               literal(v.keyframes_name) + ", " + range(v.keyframe_steps) + ", " +
               boolean(v.starting_style) + "}";
    });
    arr("tus::StaticPropertyRegistration", "property_registrations", flat.property_registrations,
        [](const StaticPropertyRegistration& v) {
            return "{" + literal(v.name) + ", " + literal(v.syntax) + ", " +
                   literal(v.initial_value) + ", " + unsigned_text(v.offset) + ", " +
                   boolean(v.universal) + ", " + boolean(v.inherits) + ", " +
                   boolean(v.has_initial_value) + "}";
        });
    arr("tus::StaticFontFeatureValues", "font_feature_values", flat.font_feature_values,
        [](const StaticFontFeatureValues& v) {
            return "{" + literal(v.family) + ", " + range(v.media) + ", " + range(v.aliases) + "}";
        });
    arr("tus::StaticFontFeatureAlias", "font_feature_aliases", flat.font_feature_aliases,
        [](const StaticFontFeatureAlias& v) {
            return "{" + literal(v.name) + ", " + range(v.values) + ", " + unsigned_text(v.kind) +
                   "}";
        });
    const std::string id(identifier);
    out += "inline constexpr tus::StaticStyleSheetView k" + id + "View = {\n";
    out += "    " + unsigned_text(flat.source_hash) + ",\n";
    for (const char* name : {"layers",
                             "diagnostics",
                             "items",
                             "declarations",
                             "classes",
                             "attributes",
                             "pseudos",
                             "compounds",
                             "combinators",
                             "complexes",
                             "selector_lists",
                             "media_conditions",
                             "media_queries",
                             "media_lists",
                             "container_conditions",
                             "container_queries",
                             "scopes",
                             "keyframe_steps",
                             "refs",
                             "keywords",
                             "colors",
                             "aggregates",
                             "property_registrations",
                             "font_feature_values",
                             "font_feature_aliases"}) {
        out += "    k" + id + "_" + name + ",\n";
    }
    out += "};\n";
    // The names the selectors hold, so the process registry resolves the symbols above.
    std::vector<std::string> symbol_names = flat.symbol_names;
    out += "inline constexpr std::array<tus::StaticSymbolEntry, " +
           std::to_string(symbol_names.size()) + "> k" + id + "_symbols";
    if (symbol_names.empty()) {
        out += "{};\n";
    } else {
        out += " = {{\n";
        for (const std::string& name : symbol_names) {
            out += "    {" + literal(name) + ", " + symbol(static_symbol(name)) + "},\n";
        }
        out += "}};\n";
    }
    out += "inline const bool k" + id + "Installed = tus::install_static_names_or_terminate(k" +
           id + "_symbols, {});\n";
    return out;
}

} // namespace tessera::ui::style
