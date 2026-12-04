// SPDX-License-Identifier: MIT

#include "windowing.hpp"
#include "windowing_selectors.hpp"

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

// What a row may be styled by: the classes its root carries, or "anything" when they are dynamic.
struct RowFacts {
    std::vector<std::string> classes;
    bool dynamic_class = false;
};

RowFacts row_facts(const ir::Node& row) {
    RowFacts facts;
    const auto found = row.props.find("className");
    if (found == row.props.end() || !found->second) {
        return facts;
    }
    const ir::Expr& value = *found->second;
    const auto* text =
        value.kind == ir::ExprKind::Literal ? std::get_if<std::string>(&value.literal) : nullptr;
    if (text == nullptr) {
        facts.dynamic_class = true;
        return facts;
    }
    std::size_t start = 0;
    while (start < text->size()) {
        const std::size_t end = text->find(' ', start);
        const std::size_t stop = end == std::string::npos ? text->size() : end;
        if (stop > start) {
            facts.classes.push_back(text->substr(start, stop - start));
        }
        start = stop + 1;
    }
    return facts;
}

// A class of a selector is matched by a row token when they are equal or the token contains it (a
// CSS module scopes a name, so `row` and its scoped form must still meet). Loose on purpose: a
// false match only keeps a list from being windowed.
bool row_may_have_class(const RowFacts& row, const std::string& name) {
    if (row.dynamic_class) {
        return true;
    }
    return std::ranges::any_of(row.classes, [&](const std::string& token) {
        return token == name || token.find(name) != std::string::npos;
    });
}

bool may_match(const SiblingSensitive& compound, const RowFacts& row) {
    return std::ranges::all_of(
        compound.classes, [&](const std::string& name) { return row_may_have_class(row, name); });
}

using Components = std::vector<ir::Component>;

const ir::Component* find_component(const Components& components, std::string_view name) {
    for (const ir::Component& component : components) {
        if (component.id == name || component.name == name) {
            return &component;
        }
    }
    return nullptr;
}

bool keeps_state(const ir::Component& component) {
    return !component.state.empty() || !component.effects.empty() || !component.refs.empty() ||
           !component.animated_values.empty() || !component.behaviors.empty() ||
           !component.services.empty() || !component.resources.empty() ||
           !component.observables.empty();
}

// The first thing in the subtree that would lose state when its row leaves the window, as a
// phrase for the diagnostic; empty when there is none. `seen` stops a recursive component.
std::string stateful_part(const Components& module, const ir::Component* owner,
                          const ir::Node& node, std::vector<std::string>& seen) {
    if (node.kind == ir::NodeKind::TextInput || node.kind == ir::NodeKind::TextArea) {
        return "a text field (its editing state)";
    }
    if (owner != nullptr) {
        for (const ir::Ref& ref : owner->refs) {
            if (ref.target == node.id) {
                return "an element with a `ref`";
            }
        }
    }
    if (node.kind == ir::NodeKind::Component) {
        const ir::Component* callee = find_component(module, node.component);
        if (callee == nullptr || keeps_state(*callee)) {
            return "`<" + (callee != nullptr ? callee->name : node.component) +
                   ">`, which keeps state";
        }
        if (std::ranges::find(seen, callee->id) == seen.end()) {
            seen.push_back(callee->id);
            std::string inner = stateful_part(module, callee, callee->root, seen);
            if (!inner.empty()) {
                return "`<" + callee->name + ">`, which contains " + inner;
            }
        }
    }
    for (const ir::Node& child : node.children) {
        std::string inner = stateful_part(module, owner, child, seen);
        if (!inner.empty()) {
            return inner;
        }
    }
    if (node.fallback) {
        return stateful_part(module, owner, *node.fallback, seen);
    }
    return {};
}

jsx::Diagnostic ineligible(const ir::Node& row, std::string message, std::string suggestion) {
    const ir::SourceSpan& at = row.source;
    return jsx::Diagnostic{"TESSERA_WINDOWING_INELIGIBLE",
                           jsx::Severity::Warning,
                           std::move(message),
                           jsx::ResolvedSpan{jsx::Span{at.offset, at.length},
                                             jsx::Location{at.line, at.column},
                                             jsx::Location{at.end_line, at.end_column}},
                           std::move(suggestion),
                           std::nullopt,
                           at.file};
}

struct Decider {
    const Components& module;
    const std::vector<SiblingSensitive>& selectors;
    std::vector<LoweringWarning>& notes;

    void walk(const ir::Component& owner, ir::Node& node) {
        if (node.loop && !node.loop->windowing.empty()) {
            decide(owner, node);
        }
        for (ir::Node& child : node.children) {
            walk(owner, child);
        }
        if (node.fallback) {
            walk(owner, *node.fallback);
        }
    }

    void reject(ir::Node& row, std::string message, std::string suggestion) {
        row.loop->windowing.clear();
        notes.push_back(LoweringWarning{
            row.source.file, ineligible(row, std::move(message), std::move(suggestion))});
    }

    void decide(const ir::Component& owner, ir::Node& row) {
        const bool forced = row.loop->windowing == "on";
        if (!forced) {
            std::vector<std::string> seen;
            const std::string part = stateful_part(module, &owner, row, seen);
            if (!part.empty()) {
                reject(row,
                       "this list is not windowed: its rows contain " + part +
                           ", which a row that leaves the window would lose",
                       "write windowing=\"on\" on the parent to accept that, or windowing=\"off\" "
                       "to keep every row");
                return;
            }
        }
        const RowFacts facts = row_facts(row);
        for (const SiblingSensitive& selector : selectors) {
            if (may_match(selector, facts)) {
                reject(row,
                       "this list is not windowed: the stylesheet has a structural or sibling "
                       "selector (`" +
                           selector.selector + "`) that can match its rows",
                       "give the rows a class that selector does not name, or write "
                       "windowing=\"off\" on the parent");
                return;
            }
        }
    }
};

} // namespace

bool apply_windowing_attribute(NodeState& state, const jsx::JsxNode& element, ir::Node& node) {
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        if (attribute.name != "windowing") {
            continue;
        }
        const bool literal = attribute.kind == jsx::JsxAttrKind::String;
        const std::string_view value =
            literal ? std::string_view(attribute.string_value) : std::string_view();
        if (!literal || (value != "off" && value != "on" && value != "auto")) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`windowing` is the string \"off\", \"on\" or \"auto\"", attribute.span,
                      "write windowing=\"off\" to keep every row of a list");
            return false;
        }
        for (ir::Node& child : node.children) {
            if (!child.loop || child.loop->windowing.empty()) {
                continue;
            }
            if (value == "off") {
                child.loop->windowing.clear();
            } else if (value == "on") {
                child.loop->windowing = "on";
            }
        }
    }
    return true;
}

void decide_windowing(LoweredModule& module, std::span<const StylesheetFile> sheets) {
    std::vector<SiblingSensitive> selectors;
    for (const StylesheetFile& sheet : sheets) {
        std::vector<SiblingSensitive> found = sibling_sensitive_selectors(sheet.text);
        selectors.insert(selectors.end(), std::make_move_iterator(found.begin()),
                         std::make_move_iterator(found.end()));
    }
    Decider decider{module.components, selectors, module.warnings};
    for (ir::Component& component : module.components) {
        decider.walk(component, component.root);
    }
}

} // namespace tessera::compiler::lowering::internal
