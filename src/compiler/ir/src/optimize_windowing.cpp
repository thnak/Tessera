// SPDX-License-Identifier: MIT

#include "optimize_windowing.hpp"
#include "tessera/compiler/ir/component.hpp"

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace tessera::compiler::ir::optimize::internal {
namespace {

// What a row may be styled by: the classes its root carries, or "anything" when they are dynamic.
struct RowFacts {
    std::vector<std::string> classes;
    bool dynamic_class = false;
};

RowFacts row_facts(const Node& row) {
    RowFacts facts;
    const auto found = row.props.find("className");
    if (found == row.props.end() || !found->second) {
        return facts;
    }
    const Expr& value = *found->second;
    const auto* text =
        value.kind == ExprKind::Literal ? std::get_if<std::string>(&value.literal) : nullptr;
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

using Components = std::vector<Component>;

const Component* find_component(const Components& components, std::string_view name) {
    for (const Component& component : components) {
        if (component.id == name || component.name == name) {
            return &component;
        }
    }
    return nullptr;
}

bool keeps_state(const Component& component) {
    return !component.state.empty() || !component.effects.empty() || !component.refs.empty() ||
           !component.animated_values.empty() || !component.behaviors.empty() ||
           !component.services.empty() || !component.resources.empty() ||
           !component.observables.empty();
}

// The first thing in the subtree that would lose state when its row leaves the window, as a
// phrase for the diagnostic; empty when there is none. `seen` stops a recursive component.
std::string stateful_part(const Components& module, const Component* owner, const Node& node,
                          std::vector<std::string>& seen) {
    if (node.kind == NodeKind::TextInput || node.kind == NodeKind::TextArea) {
        return "a text field (its editing state)";
    }
    if (owner != nullptr) {
        for (const Ref& ref : owner->refs) {
            if (ref.target == node.id) {
                return "an element with a `ref`";
            }
        }
    }
    if (node.kind == NodeKind::Component) {
        const Component* callee = find_component(module, node.component);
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
    for (const Node& child : node.children) {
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

constexpr std::string_view kPassName = "windowing";
constexpr std::string_view kPassCode = "TESSERA_OPT_WINDOWING";
constexpr std::string_view kIneligibleCode = "TESSERA_WINDOWING_INELIGIBLE";

struct Decider {
    const Components& module;
    const std::vector<SiblingSensitive>& selectors;
    RemarkSink& remarks;
    // The pass is switched off: its checks still report, and no list stays windowed.
    bool disabled = false;
    bool changed = false;

    void walk(const Component& owner, Node& node) {
        if (node.loop && !node.loop->windowing.empty()) {
            decide(owner, node);
        }
        for (Node& child : node.children) {
            walk(owner, child);
        }
        if (node.fallback) {
            walk(owner, *node.fallback);
        }
    }

    // The warning's text is `message` + ": " + `reason`; the stage that promotes it joins them.
    void reject(Node& row, std::string reason, std::string suggestion) {
        row.loop->windowing.clear();
        changed = true;
        remarks.add(Remark{std::string(kPassName), RemarkKind::Missed, kIneligibleCode, row.source,
                           "this list is not windowed", std::move(reason), std::move(suggestion),
                           true});
    }

    void accept(Node& row, bool forced) {
        if (disabled) {
            row.loop->windowing.clear();
            changed = true;
            return;
        }
        remarks.add(Remark{std::string(kPassName),
                           RemarkKind::Applied,
                           kPassCode,
                           row.source,
                           "this list is windowed",
                           forced ? "windowing=\"on\" accepts rows that keep state"
                                  : "no row keeps state and no sibling-sensitive selector can "
                                    "match the rows",
                           {},
                           false});
    }

    void decide(const Component& owner, Node& row) {
        const bool forced = row.loop->windowing == "on";
        if (!forced) {
            std::vector<std::string> seen;
            const std::string part = stateful_part(module, &owner, row, seen);
            if (!part.empty()) {
                reject(row,
                       "its rows contain " + part +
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
                       "the stylesheet has a structural or sibling selector (`" +
                           selector.selector + "`) that can match its rows",
                       "give the rows a class that selector does not name, or write "
                       "windowing=\"off\" on the parent");
                return;
            }
        }
        accept(row, forced);
    }
};

class WindowingPass final : public Pass {
public:
    std::string_view name() const override {
        return kPassName;
    }
    std::string_view code() const override {
        return kPassCode;
    }
    std::span<const std::string_view> requires_analyses() const override {
        return std::span<const std::string_view>(&kRequires, 1);
    }
    PreservedAnalyses preserves() const override {
        return PreservedAnalyses().keep<SiblingSensitiveSelectorsAnalysis>();
    }

    PassResult run(IrModule& module, AnalysisManager& analyses, RemarkSink& remarks) override {
        return decide(module, analyses, remarks, false);
    }

    // Off means no list is windowed, as `windowing="off"` on every parent: the safe state. The
    // eligibility checks still run so the warnings do not depend on the switch.
    PassResult run_disabled(IrModule& module, AnalysisManager& analyses,
                            RemarkSink& remarks) override {
        return decide(module, analyses, remarks, true);
    }

private:
    static constexpr std::string_view kRequires = SiblingSensitiveSelectorsAnalysis::kName;

    static PassResult decide(IrModule& module, AnalysisManager& analyses, RemarkSink& remarks,
                             bool disabled) {
        Decider decider{module.components, analyses.get<SiblingSensitiveSelectorsAnalysis>(),
                        remarks, disabled};
        for (Component& component : module.components) {
            decider.walk(component, component.root);
        }
        return decider.changed ? PassResult::Changed : PassResult::Unchanged;
    }
};

} // namespace

SiblingSensitiveSelectorsAnalysis::Result
SiblingSensitiveSelectorsAnalysis::compute(const IrModule&, const ProjectInputs& inputs) {
    Result selectors;
    for (const StylesheetText& sheet : inputs.stylesheets) {
        std::vector<SiblingSensitive> found = sibling_sensitive_selectors(sheet.text);
        selectors.insert(selectors.end(), std::make_move_iterator(found.begin()),
                         std::make_move_iterator(found.end()));
    }
    return selectors;
}

std::unique_ptr<Pass> make_windowing_pass() {
    return std::make_unique<WindowingPass>();
}

} // namespace tessera::compiler::ir::optimize::internal
