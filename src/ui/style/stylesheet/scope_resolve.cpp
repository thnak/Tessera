// SPDX-License-Identifier: MIT

#include "scope_resolve.hpp"
#include "selector/selector_text.hpp"
#include "tessera/ui/style/selector/selector.hpp"

#include <memory>
#include <string>
#include <utility>

namespace tessera::ui::style {

namespace {

bool is_scope(const PseudoClass& pseudo) {
    return !pseudo.pseudo_element && pseudo.name == "scope";
}

bool contains_scope(const SelectorList& list) {
    for (const ComplexSelector& complex : list.selectors) {
        for (const CompoundSelector& compound : complex.compounds) {
            for (const PseudoClass& pseudo : compound.pseudos) {
                if (is_scope(pseudo) ||
                    (pseudo.nested != nullptr && contains_scope(*pseudo.nested))) {
                    return true;
                }
            }
        }
    }
    return false;
}

void rewrite(SelectorList& list, const std::shared_ptr<const SelectorList>& start,
             const std::string& start_text) {
    for (ComplexSelector& complex : list.selectors) {
        for (CompoundSelector& compound : complex.compounds) {
            for (PseudoClass& pseudo : compound.pseudos) {
                if (is_scope(pseudo)) {
                    pseudo.name = "is";
                    pseudo.argument = start_text;
                    pseudo.nested = start;
                } else if (pseudo.nested != nullptr && contains_scope(*pseudo.nested)) {
                    SelectorList copy = *pseudo.nested;
                    rewrite(copy, start, start_text);
                    pseudo.nested = std::make_shared<const SelectorList>(std::move(copy));
                }
            }
        }
    }
}

} // namespace

std::optional<SelectorList> resolve_scope_pseudo(const SelectorList& selectors,
                                                 const std::vector<ScopeRegion>& scopes) {
    if (scopes.empty() || !contains_scope(selectors)) {
        return std::nullopt;
    }
    const auto start = std::make_shared<const SelectorList>(scopes.back().start);
    SelectorList resolved = selectors;
    rewrite(resolved, start, selector_list_text(*start));
    return resolved;
}

} // namespace tessera::ui::style
