// SPDX-License-Identifier: MIT

// The engine's selector-support answer (stylesheet-v1 section 6.4): whether a selector list parses
// and every pseudo-class/pseudo-element in it has implemented matching semantics. `@supports
// selector(...)` evaluates with this. Split from selector.cpp (the parser) for the file limits.

#include "tessera/ui/style/selector/selector.hpp"

#include <algorithm>
#include <string_view>

namespace tessera::ui::style {
namespace {

bool is_supported_pseudo_class(std::string_view name) {
    return name == "hover" || name == "active" || name == "focus" || name == "focus-visible" ||
           name == "focus-within" || name == "disabled" || name == "enabled" || name == "checked" ||
           name == "required" || name == "optional" || name == "visited" || name == "root" ||
           name == "scope" || name == "empty" || name == "first-child" || name == "last-child" ||
           name == "only-child" || name == "first-of-type" || name == "last-of-type" ||
           name == "nth-child" || name == "nth-last-child" || name == "not" || name == "is" ||
           name == "where" ||
           // `:has()` is matched (issue #622), so `@supports selector(:has(a))` answers true.
           name == "has" ||
           // Element-transitions presence states (ADR-139; element-transitions-v1 section 3.3).
           name == "entering" || name == "exiting" ||
           // `:host` / `:host(<compound-selector>)` matches the boundary root (ADR-141 section 3).
           name == "host";
}

// `::part()`, `::selection`, `::placeholder`, `::marker` and `::slotted()` match scene nodes; the
// `::view-transition*` pseudo-elements are matched by the view-transition pseudo-style resolver
// (ADR-139). The parse-only ones (`::before`, `::after`) never match, so
// `@supports selector(::before)` answers false. `::marker` styles the outside list marker
// (docs/design/counters.md).
bool is_supported_pseudo_element(std::string_view name) {
    return name == "part" || name == "selection" || name == "marker" || name == "slotted" ||
           name == "placeholder" || name == "view-transition" || name == "view-transition-group" ||
           name == "view-transition-image-pair" || name == "view-transition-old" ||
           name == "view-transition-new";
}

bool list_supported(const SelectorList& list);

bool compound_supported(const CompoundSelector& compound) {
    for (const PseudoClass& pseudo : compound.pseudos) {
        if (pseudo.pseudo_element) {
            if (!is_supported_pseudo_element(pseudo.name) ||
                (pseudo.nested != nullptr && !list_supported(*pseudo.nested))) {
                return false;
            }
            continue;
        }
        if (!is_supported_pseudo_class(pseudo.name)) {
            return false;
        }
        if (pseudo.nested != nullptr && !list_supported(*pseudo.nested)) {
            return false;
        }
    }
    return true;
}

bool list_supported(const SelectorList& list) {
    return std::all_of(list.selectors.begin(), list.selectors.end(),
                       [](const ComplexSelector& selector) {
                           return std::all_of(selector.compounds.begin(), selector.compounds.end(),
                                              compound_supported);
                       });
}

} // namespace

bool selector_supported(std::string_view text) {
    const SelectorParseResult parsed = parse_selector_list(text);
    if (!parsed.ok || parsed.list.selectors.empty()) {
        return false;
    }
    return list_supported(parsed.list);
}

} // namespace tessera::ui::style
