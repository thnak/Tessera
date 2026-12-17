// SPDX-License-Identifier: MIT

#include "deferred_shorthand.hpp"
#include "property_registry_declaration.hpp"
#include "substitution.hpp"
#include "var_scan.hpp"

#include <algorithm>
#include <cctype>

namespace tessera::ui::style::detail {
namespace {

constexpr std::string_view kPrefix = "var(\x01";
constexpr char kSeparator = '\x01';

// The expander is stateless, so one registry serves every resolution; it is built on the first
// marker, never for a style that has none.
const PropertyRegistry& expander() {
    static const PropertyRegistry registry;
    return registry;
}

} // namespace

bool is_deferrable_shorthand(std::string_view property) {
    return property == "background" || property == "outline" || property == "font" ||
           property == "border" ||
           property == "border-top" || property == "border-right" || property == "border-bottom" ||
           property == "border-left" || property == "border-inline-start" ||
           property == "border-inline-end";
}

bool is_lone_substitution(std::string_view value) {
    int depth = 0;
    for (const char c : value) {
        if (c == '(') {
            ++depth;
        } else if (c == ')') {
            --depth;
        } else if (depth == 0 && std::isspace(static_cast<unsigned char>(c)) != 0) {
            return false;
        }
    }
    return has_substitution_function(value);
}

bool is_deferred_value(std::string_view value) {
    return value.size() > kPrefix.size() && value.substr(0, kPrefix.size()) == kPrefix;
}

PropertyExpansionResult defer_shorthand(const Declaration& declaration, std::string_view property,
                                        const std::vector<std::string>& longhands) {
    std::string marker(kPrefix);
    marker.append(property);
    marker.push_back(kSeparator);
    marker.append(declaration.value);
    marker.push_back(')');
    PropertyExpansionResult result;
    result.declarations.reserve(longhands.size());
    for (const std::string& longhand : longhands) {
        result.declarations.push_back(
            registry_detail::make_declaration(declaration, longhand, marker));
    }
    return result;
}

ResolvedShorthand expand_resolved_shorthand(std::string_view shorthand, std::string_view text) {
    ResolvedShorthand out;
    PropertyExpansionResult expanded =
        expander().expand(Declaration{std::string(shorthand), std::string(text), false, 0});
    if (expanded.declarations.empty()) {
        out.message = expanded.diagnostics.empty()
                          ? "the substituted shorthand value is not valid"
                          : "the substituted shorthand value is not valid: " +
                                expanded.diagnostics.front().message;
        return out;
    }
    out.values.reserve(expanded.declarations.size());
    for (Declaration& declaration : expanded.declarations) {
        out.values.emplace_back(std::move(declaration.property), std::move(declaration.value));
    }
    return out;
}

DeferredResolution::Outcome DeferredResolution::longhand(std::string_view value,
                                                         std::string_view property,
                                                         std::vector<StyleDiagnostic>* diagnostics,
                                                         const Substitute& substitute) {
    auto at = std::find_if(entries_.begin(), entries_.end(),
                           [&](const Entry& entry) { return entry.marker == value; });
    if (at == entries_.end()) {
        const std::string_view body =
            value.substr(kPrefix.size(), value.size() - kPrefix.size() - 1);
        const std::size_t split = body.find(kSeparator);
        const std::string_view shorthand = body.substr(0, split);
        const std::string_view text =
            split == std::string_view::npos ? std::string_view{} : body.substr(split + 1);
        Entry entry;
        entry.marker = std::string(value);
        SubstitutedText substituted = substitute(text);
        entry.continuous = substituted.continuous;
        std::string message;
        StyleDiagnosticKind kind = StyleDiagnosticKind::UnresolvedVar;
        if (substituted.text) {
            const std::string trimmed = trim(*substituted.text);
            if (!trimmed.empty()) {
                entry.resolved = expand_resolved_shorthand(shorthand, trimmed);
                message = entry.resolved.message;
                kind = entry.resolved.kind;
            }
        }
        if (entry.resolved.values.empty() && message.empty()) {
            message = "var() or env() reference has no usable value";
        }
        if (!message.empty() && diagnostics != nullptr) {
            diagnostics->push_back(StyleDiagnostic{kind, 0, std::string(shorthand), message});
        }
        entries_.push_back(std::move(entry));
        at = entries_.end() - 1;
    }
    Outcome outcome;
    outcome.continuous = at->continuous;
    for (const auto& [name, text] : at->resolved.values) {
        if (name == property) {
            outcome.value = text;
            break;
        }
    }
    return outcome;
}

} // namespace tessera::ui::style::detail
