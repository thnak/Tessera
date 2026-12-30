// SPDX-License-Identifier: MIT

#include "selector_limits.hpp"
#include "selector_locality.hpp"
#include "selector_match_helpers.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/selector/selector_match.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <string>
#include <string_view>
#include <system_error>

namespace tessera::ui::style {

using tessera::detail::lower;
namespace {

bool has_class(const StyleNode& node, Symbol name) {
    return std::find(node.classes.begin(), node.classes.end(), name) != node.classes.end();
}

// Every name of a `::part(<ident>+)` argument must be present on the element (stylesheet-v1 6.3).
bool has_all_part_names(const PseudoClass& pseudo, const StyleNode& node) {
    if (node.part_list == ClassList::None) {
        return false;
    }
    for (std::size_t index = 0;; ++index) {
        const std::string_view name = part_name_at(pseudo.argument, index);
        if (name.empty()) {
            return index != 0;
        }
        if (!has_part_name(node.part_text(), name)) {
            return false;
        }
    }
}

const StyleNode* nearest_boundary_root(const StyleNode& node) {
    for (const StyleNode* current = &node; current != nullptr; current = current->parent) {
        if (current->boundary_root) {
            return current;
        }
    }
    return nullptr;
}

bool match_pseudo(const PseudoClass& pseudo, const StyleNode& node, const StyleNode* host);

bool match_logical(const PseudoClass& pseudo, const StyleNode& node, const StyleNode* host) {
    return pseudo.nested != nullptr && matches(*pseudo.nested, node, host);
}

bool match_pseudo(const PseudoClass& pseudo, const StyleNode& node, const StyleNode* host) {
    if (pseudo.pseudo_element) {
        return false;
    }
    if (is_host_pseudo(pseudo)) {
        if (host == nullptr || &node != host) {
            return false;
        }
        return pseudo.nested == nullptr || matches(*pseudo.nested, node, nullptr);
    }
    if (pseudo.name == "has") {
        if (is_focus_visible_within(pseudo)) {
            return has_state(node.state, PseudoState::FocusVisibleWithin);
        }
        return matches_has(pseudo, node, host);
    }
    // ADR-139: `:entering`/`:exiting` match the presence-controlled node and its descendants.
    constexpr struct {
        std::string_view name;
        PseudoState flag;
        bool ancestors;
    } kFlags[] = {{"hover", PseudoState::Hover, false},
                  {"active", PseudoState::Active, false},
                  {"focus", PseudoState::Focus, false},
                  {"focus-visible", PseudoState::FocusVisible, false},
                  {"focus-within", PseudoState::FocusWithin, false},
                  {"disabled", PseudoState::Disabled, false},
                  {"checked", PseudoState::Checked, false},
                  {"required", PseudoState::Required, false},
                  {"entering", PseudoState::Entering, true},
                  {"exiting", PseudoState::Exiting, true}};
    for (const auto& [name, flag, ancestors] : kFlags) {
        if (pseudo.name != name) {
            continue;
        }
        for (const StyleNode* up = &node; up != nullptr; up = up->parent) {
            if (has_state(up->state, flag)) {
                return true;
            }
            if (!ancestors) {
                break;
            }
        }
        return false;
    }
    if (pseudo.name == "enabled") {
        return !has_state(node.state, PseudoState::Disabled);
    }
    if (pseudo.name == "optional") {
        return !has_state(node.state, PseudoState::Required);
    }
    if (pseudo.name == "visited") {
        return false;
    }
    if (pseudo.name == "root") {
        return node.parent == nullptr;
    }
    if (pseudo.name == "scope") {
        // The cascade rewrites `:scope` inside `@scope` to `:is(<start>)`; this is implicit scope.
        return node.scope_root || node.parent == nullptr;
    }
    if (pseudo.name == "empty") {
        return node.children().empty() && !node.has_text;
    }
    if (pseudo.name == "first-child") {
        return node.parent != nullptr && !node.parent->children().empty() &&
               node.parent->children().front() == &node;
    }
    if (pseudo.name == "last-child") {
        return node.parent != nullptr && !node.parent->children().empty() &&
               node.parent->children().back() == &node;
    }
    if (pseudo.name == "only-child") {
        return node.parent != nullptr && node.parent->children().size() == 1;
    }
    if (pseudo.name == "first-of-type") {
        return detail::is_first_of_type(node);
    }
    if (pseudo.name == "last-of-type") {
        return detail::is_last_of_type(node);
    }
    if (pseudo.name == "nth-child" || pseudo.name == "nth-last-child") {
        int a = 0;
        int b = 0;
        if (!detail::parse_nth(pseudo.argument, a, b) || node.parent == nullptr) {
            return false;
        }
        int index = detail::child_index(node);
        if (pseudo.name == "nth-last-child") {
            index = static_cast<int>(node.parent->children().size()) - index + 1;
        }
        return detail::matches_nth(a, b, index);
    }
    if (pseudo.name == "not") {
        return !match_logical(pseudo, node, host);
    }
    if (pseudo.name == "is" || pseudo.name == "where") {
        return match_logical(pseudo, node, host);
    }
    return false;
}

// The host side of a `::part()` compound: the tag, id, classes, attributes and pseudo-classes
// written before the part pseudo-element all describe the component instance, not the part element.
// `part_index` is the position of `::part()` in `selector.pseudos`.
bool matches_host_side(const CompoundSelector& selector, const StyleNode& host,
                       std::size_t part_index, const StyleNode* boundary_host) {
    if (selector.tag != Symbol::None && selector.tag != host.tag) {
        return false;
    }
    if (selector.id != Symbol::None && selector.id != host.id) {
        return false;
    }
    for (const Symbol name : selector.classes) {
        if (!has_class(host, name)) {
            return false;
        }
    }
    for (const AttributeSelector& attribute : selector.attributes) {
        if (!detail::match_attribute(attribute, host)) {
            return false;
        }
    }
    for (std::size_t i = 0; i < part_index; ++i) {
        if (!match_pseudo(selector.pseudos[i], host, boundary_host)) {
            return false;
        }
    }
    return true;
}

bool matches_slotted(const PseudoClass& pseudo, const StyleNode& node, const StyleNode* host) {
    if (host == nullptr || !node.slotted || pseudo.nested == nullptr) {
        return false;
    }
    if (nearest_boundary_root(node) != host) {
        return false;
    }
    return matches(*pseudo.nested, node, nullptr);
}

bool matches_compound(const CompoundSelector& selector, const StyleNode& node,
                      std::string_view element = {}, const StyleNode* host = nullptr) {
    const std::size_t part_index = part_pseudo_index(selector);
    if (part_index != selector.pseudos.size()) {
        // Crossing the component boundary once: the node must be a part with every requested name,
        // it must sit inside a component, and the host side must match that nearest host. Only the
        // pseudo-classes written after `::part()` describe the part element itself.
        if (!has_all_part_names(selector.pseudos[part_index], node) || node.host == nullptr) {
            return false;
        }
        if (!matches_host_side(selector, *node.host, part_index, host)) {
            return false;
        }
        for (std::size_t i = part_index + 1; i < selector.pseudos.size(); ++i) {
            if (!match_pseudo(selector.pseudos[i], node, host)) {
                return false;
            }
        }
        return true;
    }
    const auto slotted =
        std::find_if(selector.pseudos.begin(), selector.pseudos.end(),
                     [](const PseudoClass& pseudo) { return is_slotted_pseudo(pseudo); });
    if (slotted != selector.pseudos.end() && !matches_slotted(*slotted, node, host)) {
        return false;
    }

    if (selector.tag != Symbol::None && selector.tag != node.tag &&
        selector.tag != node.alias_tag) {
        return false;
    }
    if (selector.id != Symbol::None && selector.id != node.id) {
        return false;
    }
    for (const Symbol name : selector.classes) {
        if (!has_class(node, name)) {
            return false;
        }
    }
    for (const AttributeSelector& attribute : selector.attributes) {
        if (!detail::match_attribute(attribute, node)) {
            return false;
        }
    }
    for (const PseudoClass& pseudo : selector.pseudos) {
        // `::slotted()` was checked above against the host context; it styles the slotted element
        // itself. The pseudo-element a pseudo-element match asks for describes a box of the node,
        // not a condition on it, so it is skipped; any other pseudo-element still never matches.
        if (is_slotted_pseudo(pseudo) ||
            (pseudo.pseudo_element && !element.empty() && pseudo.name == element)) {
            continue;
        }
        if (!match_pseudo(pseudo, node, host)) {
            return false;
        }
    }
    return true;
}

bool match_at(const ComplexSelector& selector, std::size_t index, const StyleNode& node,
              std::string_view element = {}, const StyleNode* host = nullptr) {
    if (!matches_compound(selector.compounds[index], node,
                          index + 1 == selector.compounds.size() ? element : std::string_view{},
                          host)) {
        return false;
    }
    if (index == 0) {
        return true;
    }

    const Combinator combinator = selector.combinators[index - 1];
    if (node.parent == nullptr) {
        return false;
    }

    if (combinator == Combinator::Child) {
        return match_at(selector, index - 1, *node.parent, {}, host);
    }
    if (combinator == Combinator::Descendant) {
        for (const StyleNode* ancestor = node.parent; ancestor != nullptr;
             ancestor = ancestor->parent) {
            if (match_at(selector, index - 1, *ancestor, {}, host)) {
                return true;
            }
        }
        return false;
    }

    const auto& siblings = node.parent->children();
    const auto position = std::find(siblings.begin(), siblings.end(), &node);
    if (position == siblings.end()) {
        return false;
    }
    if (combinator == Combinator::AdjacentSibling) {
        return position != siblings.begin() &&
               match_at(selector, index - 1, **(position - 1), {}, host);
    }
    for (auto it = siblings.begin(); it != position; ++it) {
        if (match_at(selector, index - 1, **it, {}, host)) {
            return true;
        }
    }
    return false;
}

} // namespace

bool matches(const CompoundSelector& selector, const StyleNode& node) {
    return matches_compound(selector, node, {}, nearest_boundary_root(node));
}

bool matches(const CompoundSelector& selector, const StyleNode& node, const StyleNode* host) {
    return matches_compound(selector, node, {}, host);
}

bool matches(const ComplexSelector& selector, const StyleNode& node) {
    return matches(selector, node, nearest_boundary_root(node));
}

bool matches(const ComplexSelector& selector, const StyleNode& node, const StyleNode* host) {
    // A selector past the compound cap is refused here too, not only in the parser: a stylesheet
    // blob reader or a hand-built `ComplexSelector` can bypass `parse_selector_list`, and
    // `match_at` recurses once per compound (issue #1510). Checks the combinators' size as well, so
    // a malformed selector whose lists disagree cannot index past its compounds.
    if (selector.compounds.empty() || selector.compounds.size() > kMaxSelectorCompounds ||
        selector.combinators.size() + 1 != selector.compounds.size()) {
        return false;
    }
    return match_at(selector, selector.compounds.size() - 1, node, {}, host);
}

bool matches_pseudo_element(const ComplexSelector& selector, std::string_view element,
                            const StyleNode& node) {
    if (element.empty() || selector.compounds.empty() ||
        selector.compounds.size() > kMaxSelectorCompounds ||
        selector.combinators.size() + 1 != selector.compounds.size()) {
        return false;
    }
    const CompoundSelector& subject = selector.compounds.back();
    const bool names_element =
        std::any_of(subject.pseudos.begin(), subject.pseudos.end(),
                    [&](const PseudoClass& p) { return p.pseudo_element && p.name == element; });
    return names_element && match_at(selector, selector.compounds.size() - 1, node, element);
}

bool matches(const SelectorList& selectors, const StyleNode& node) {
    return matches(selectors, node, nearest_boundary_root(node));
}

bool matches(const SelectorList& selectors, const StyleNode& node, const StyleNode* host) {
    for (const ComplexSelector& selector : selectors.selectors) {
        if (matches(selector, node, host)) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::ui::style
