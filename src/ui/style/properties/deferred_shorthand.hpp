// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/syntax/parser.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style::detail {

// Deferred shorthand expansion (issue #1880, stylesheet-v1 section 9). A shorthand such as
// `border: var(--w) solid var(--c)` cannot be split into longhands before its custom properties
// are known, so preparation emits every longhand of the shorthand with one marker value,
// `var(\x01<shorthand>\x01<text>)`. The cascade then orders and prioritises each longhand as it
// does any declaration (a later `border-top-color` still wins, `!important` still applies). At
// computed-value time `resolve_variables` substitutes the text, expands it with the ordinary
// shorthand expander and keeps the one longhand the marker stands for. The marker starts with
// `var(`, so the existing "does this value reference a custom property" scan finds it at no extra
// cost, and the text lives in the value itself, so a prepared sheet written to a blob needs no side
// table. A style without such a shorthand never meets any of this code.

// Whether `property` (normalised) is a shorthand this expansion applies to.
[[nodiscard]] bool is_deferrable_shorthand(std::string_view property);

// True when `value` is a single component that is a `var()`/`env()` call or contains one
// (`border: var(--all)`), which cannot be classified into slots at preparation time.
[[nodiscard]] bool is_lone_substitution(std::string_view value);

// The marker declarations for every longhand of `property`.
[[nodiscard]] PropertyExpansionResult defer_shorthand(const Declaration& declaration,
                                                      std::string_view property,
                                                      const std::vector<std::string>& longhands);

[[nodiscard]] bool is_deferred_value(std::string_view value);

// A shorthand's substituted text expanded to longhand (name, value) pairs; empty on failure, with
// `message` set.
struct ResolvedShorthand {
    std::vector<std::pair<std::string, std::string>> values;
    std::string message;
    StyleDiagnosticKind kind = StyleDiagnosticKind::InvalidShorthand;
};
[[nodiscard]] ResolvedShorthand expand_resolved_shorthand(std::string_view shorthand,
                                                          std::string_view text);

// What substituting a marker's text produced: the text (null when a reference had no usable value)
// and whether it read a continuous `env()` variable.
struct SubstitutedText {
    std::optional<std::string> text;
    bool continuous = false;
};

// The per-`resolve_variables` memo of resolved markers, so a `border` shorthand's twelve longhands
// substitute and expand once and report a failure once. Allocates nothing until a marker is met.
class DeferredResolution {
public:
    struct Outcome {
        std::optional<std::string> value;
        bool continuous = false;
    };
    using Substitute = std::function<SubstitutedText(std::string_view)>;

    // The value of `property` for the marker `value`, or null when the declaration is invalid at
    // computed-value time (a diagnostic was appended once per marker).
    [[nodiscard]] Outcome longhand(std::string_view value, std::string_view property,
                                   std::vector<StyleDiagnostic>* diagnostics,
                                   const Substitute& substitute);

private:
    struct Entry {
        std::string marker;
        ResolvedShorthand resolved;
        bool continuous = false;
    };
    std::vector<Entry> entries_;
};

} // namespace tessera::ui::style::detail
