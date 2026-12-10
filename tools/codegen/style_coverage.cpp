// SPDX-License-Identifier: MIT
//
// See style_coverage.hpp. The classifier walks each component template with its ancestor chain and
// evaluates every selector of every sheet against each element, combining the compounds of a
// complex selector from the right: False wins, otherwise the most dynamic class wins.

#include "style_coverage.hpp"

#include <algorithm>
#include <sstream>
#include <string_view>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::cli {

namespace {

namespace style = tessera::ui::style;
namespace ir = tessera::compiler::ir;

// What the template says about one element.
struct Element {
    std::string tag;   // the node kind's name, lower-cased
    std::string alias; // the HTML tag it was written as (`div`), lower-cased; may be empty
    std::vector<std::string> classes; // when classes_static
    bool classes_static = true;
    bool has_dynamic_style = false;  // an inline `style` value that is not a literal
    const Element* parent = nullptr; // inside the component; null for the template root
};

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool is_state_pseudo(std::string_view name) {
    static constexpr std::string_view kStates[] = {"hover",         "active",   "focus",
                                                   "focus-visible", "disabled", "checked",
                                                   "required",      "enabled",  "focus-within"};
    return std::find(std::begin(kStates), std::end(kStates), name) != std::end(kStates);
}

// The result of one compound (or a combination): a class plus the reason when it is Context or
// Dynamic.
struct Verdict {
    RuleClass value = RuleClass::StaticTrue;
    std::string reason;
};

int severity(RuleClass value) {
    switch (value) {
    case RuleClass::StaticTrue:
        return 0;
    case RuleClass::State:
        return 1;
    case RuleClass::Env:
        return 2;
    case RuleClass::Context:
        return 3;
    case RuleClass::Dynamic:
        return 4;
    default:
        return 0;
    }
}

Verdict worse(Verdict a, Verdict b) {
    return severity(b.value) > severity(a.value) ? b : a;
}

const Verdict kFalse{RuleClass::StaticFalse, {}};

Verdict match_compound(const style::CompoundSelector& compound, const Element& element) {
    Verdict result;
    if (compound.tag != style::Symbol::None) {
        // The engine matches a tag selector against the node kind's name and against the HTML alias
        // the element was written with (`div`, `span`), which lowering keeps in `props["tag"]`.
        const std::string wanted = lower(style::symbols().name(compound.tag));
        if (wanted != element.tag && wanted != element.alias) {
            return kFalse;
        }
    }
    if (compound.id != style::Symbol::None) {
        return {RuleClass::Dynamic, "id selector"};
    }
    if (!compound.attributes.empty()) {
        return {RuleClass::Dynamic, "attribute selector"};
    }
    if (!compound.classes.empty()) {
        if (!element.classes_static) {
            return {RuleClass::Dynamic, "dynamic className"};
        }
        for (const style::Symbol symbol : compound.classes) {
            const std::string wanted(style::symbols().name(symbol));
            if (std::find(element.classes.begin(), element.classes.end(), wanted) ==
                element.classes.end()) {
                return kFalse;
            }
        }
    }
    for (const style::PseudoClass& pseudo : compound.pseudos) {
        if (pseudo.pseudo_element) {
            result = worse(
                result,
                {style::is_part_pseudo(pseudo) ? RuleClass::Context : RuleClass::Dynamic,
                 style::is_part_pseudo(pseudo) ? "::part (component boundary)" : "pseudo-element"});
        } else if (is_state_pseudo(lower(pseudo.name))) {
            result = worse(result, {RuleClass::State, {}});
        } else {
            result = worse(result, {RuleClass::Dynamic, ":" + lower(pseudo.name)});
        }
    }
    return result;
}

// Compound `index` of `selector` matched against `element`, with the compounds to its left matched
// against the ancestors.
Verdict match_from(const style::ComplexSelector& selector, std::size_t index,
                   const Element& element) {
    Verdict here = match_compound(selector.compounds[index], element);
    if (here.value == RuleClass::StaticFalse || index == 0) {
        return here;
    }
    const style::Combinator combinator = selector.combinators[index - 1];
    if (combinator == style::Combinator::AdjacentSibling ||
        combinator == style::Combinator::GeneralSibling) {
        return worse(here, {RuleClass::Dynamic, "sibling combinator"});
    }
    // Descendant tries every ancestor; Child only the parent.
    Verdict best = kFalse;
    bool reached_root = false;
    for (const Element* at = element.parent; at != nullptr; at = at->parent) {
        const Verdict candidate = match_from(selector, index - 1, *at);
        if (candidate.value != RuleClass::StaticFalse) {
            if (best.value == RuleClass::StaticFalse ||
                severity(candidate.value) < severity(best.value)) {
                best = candidate;
            }
        }
        if (combinator == style::Combinator::Child) {
            break;
        }
        reached_root = at->parent == nullptr;
    }
    if (element.parent == nullptr) {
        reached_root = true;
    }
    if (best.value == RuleClass::StaticFalse) {
        // Nothing inside the template matches. An ancestor outside the component still might.
        return reached_root ? worse(here, {RuleClass::Context, "ancestor outside the component"})
                            : kFalse;
    }
    return worse(here, best);
}

Verdict classify(const style::PreparedItem& rule, const Element& element) {
    Verdict best = kFalse;
    for (const style::ComplexSelector& selector : rule.selectors.selectors) {
        if (selector.compounds.empty()) {
            continue;
        }
        const Verdict candidate = match_from(selector, selector.compounds.size() - 1, element);
        if (candidate.value != RuleClass::StaticFalse &&
            (best.value == RuleClass::StaticFalse ||
             severity(candidate.value) < severity(best.value))) {
            best = candidate;
        }
    }
    if (best.value == RuleClass::StaticFalse) {
        return best;
    }
    if (!rule.scopes.empty()) {
        best = worse(best, {RuleClass::Context, "@scope"});
    }
    if (!rule.media.empty() || !rule.containers.empty()) {
        best = worse(best, {RuleClass::Env, {}});
    }
    return best;
}

bool literal_string(const ir::Expr* expr, std::string& out) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return false;
    }
    const std::string* text = std::get_if<std::string>(&expr->literal);
    if (text == nullptr) {
        return false;
    }
    out = *text;
    return true;
}

std::vector<std::string> split_classes(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream stream(text);
    for (std::string word; stream >> word;) {
        out.push_back(word);
    }
    return out;
}

// Flattens one template into elements. Boundary nodes that own no scene element (Suspense,
// ErrorBoundary, Slot) only pass their ancestors on; a Component instance is an element whose
// inside belongs to another template.
void collect(const ir::Node& node, const Element* parent,
             std::vector<std::unique_ptr<Element>>& out) {
    // A Stage3D is data of its Stage's scene, not an element a stylesheet can select (ADR-126).
    if (node.kind == ir::NodeKind::Stage3D) {
        return;
    }
    const Element* inner_parent = parent;
    const bool owns_element = node.kind != ir::NodeKind::Suspense &&
                              node.kind != ir::NodeKind::ErrorBoundary &&
                              node.kind != ir::NodeKind::Slot;
    if (owns_element) {
        auto element = std::make_unique<Element>();
        // A Stage is a `View` to the scene (ADR-126).
        element->tag = node.kind == ir::NodeKind::Component ? lower(node.component)
                       : node.kind == ir::NodeKind::Stage   ? std::string("view")
                                                            : lower(ir::node_kind_name(node.kind));
        element->parent = parent;
        std::string alias_text;
        if (const auto alias_prop = node.props.find("tag");
            alias_prop != node.props.end() &&
            literal_string(alias_prop->second.get(), alias_text)) {
            element->alias = lower(alias_text);
        }
        const auto class_prop = node.props.find("className");
        if (class_prop != node.props.end()) {
            std::string text;
            if (literal_string(class_prop->second.get(), text)) {
                element->classes = split_classes(text);
            } else {
                element->classes_static = false;
            }
        }
        for (const auto& [name, value] : node.style) {
            std::string ignored;
            if (!literal_string(value.get(), ignored)) {
                element->has_dynamic_style = true;
            }
        }
        inner_parent = element.get();
        out.push_back(std::move(element));
    }
    for (const ir::Node& child : node.children) {
        collect(child, inner_parent, out);
    }
    if (node.fallback) {
        collect(*node.fallback, inner_parent, out);
    }
    if (node.item_template) {
        collect(*node.item_template, inner_parent, out);
    }
}

} // namespace

const char* rule_class_name(RuleClass value) noexcept {
    switch (value) {
    case RuleClass::StaticTrue:
        return "static-true";
    case RuleClass::StaticFalse:
        return "static-false";
    case RuleClass::State:
        return "state";
    case RuleClass::Env:
        return "env";
    case RuleClass::Context:
        return "context";
    case RuleClass::Dynamic:
        return "dynamic";
    case RuleClass::Count:
        break;
    }
    return "?";
}

StyleCoverage analyze_style_coverage(const ir::IrModule& module,
                                     std::span<const style::PreparedStyleSheet> sheets) {
    StyleCoverage coverage;
    std::vector<const style::PreparedItem*> rules;
    for (const style::PreparedStyleSheet& sheet : sheets) {
        for (const style::PreparedItem& item : sheet.items) {
            if (item.kind == style::PreparedItemKind::Rule) {
                rules.push_back(&item);
            }
        }
    }
    coverage.rules = rules.size();
    for (const ir::Component& component : module.components) {
        std::vector<std::unique_ptr<Element>> elements;
        collect(component.root, nullptr, elements);
        for (const std::unique_ptr<Element>& element : elements) {
            ++coverage.elements;
            bool resolvable = element->classes_static && !element->has_dynamic_style;
            if (!element->classes_static) {
                ++coverage.reasons["dynamic className on an element"];
            }
            if (element->has_dynamic_style) {
                ++coverage.reasons["dynamic inline style on an element"];
            }
            for (const style::PreparedItem* rule : rules) {
                const Verdict verdict = classify(*rule, *element);
                ++coverage.pairs[static_cast<std::size_t>(verdict.value)];
                if (verdict.value == RuleClass::Context || verdict.value == RuleClass::Dynamic) {
                    resolvable = false;
                    // A dynamic className is counted once per element above, not once per rule.
                    if (verdict.reason != "dynamic className") {
                        ++coverage.reasons[verdict.reason];
                    }
                }
            }
            if (resolvable) {
                ++coverage.resolvable;
            }
        }
    }
    return coverage;
}

std::string format_style_coverage(const StyleCoverage& coverage) {
    std::ostringstream out;
    out << "style coverage: " << coverage.elements << " elements, " << coverage.rules << " rules\n";
    for (std::size_t index = 0; index < static_cast<std::size_t>(RuleClass::Count); ++index) {
        out << "  " << rule_class_name(static_cast<RuleClass>(index)) << ": "
            << coverage.pairs[index] << "\n";
    }
    const double percent = coverage.elements == 0
                               ? 0.0
                               : 100.0 * static_cast<double>(coverage.resolvable) /
                                     static_cast<double>(coverage.elements);
    out << "elements resolvable at build time: " << coverage.resolvable << " of "
        << coverage.elements << " (" << static_cast<int>(percent + 0.5) << "%)\n";
    std::vector<std::pair<std::string, std::size_t>> reasons(coverage.reasons.begin(),
                                                             coverage.reasons.end());
    std::sort(reasons.begin(), reasons.end(), [](const auto& a, const auto& b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    for (const auto& [reason, count] : reasons) {
        out << "  not static: " << reason << " x" << count << "\n";
    }
    return out.str();
}

} // namespace tessera::compiler::codegen::cli
