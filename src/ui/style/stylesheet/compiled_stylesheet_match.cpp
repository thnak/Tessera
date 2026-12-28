// SPDX-License-Identifier: MIT

// Matching rules and their cascade hand-off, split from compiled_stylesheet.cpp (at the file-size
// budget) when the isolation-boundary filter (ADR-141 section 3) was added.

#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <vector>

namespace tessera::ui::style {
namespace {

// Whether `node` sits inside `region` (issue #622): some ancestor (or the node itself) matches
// `start`, and no ancestor between that one and the node matches `end`. The nearest matching start
// wins, which is what makes a nested `@scope` a region rather than a union of every ancestor.
bool in_scope(const ScopeRegion& region, const StyleNode& node) {
    const StyleNode* start = nullptr;
    for (const StyleNode* current = &node; current != nullptr; current = current->parent) {
        if (matches(region.start, *current)) {
            start = current;
            break;
        }
    }
    if (start == nullptr) {
        return false;
    }
    if (!region.has_end) {
        return true;
    }
    // Walk from the node up to (but not including) the start element: an `end` in between closes
    // the region before the node.
    for (const StyleNode* current = &node; current != nullptr && current != start;
         current = current->parent) {
        if (matches(region.end, *current)) {
            return false;
        }
    }
    return true;
}

} // namespace

std::vector<CompiledStyleSheet::MatchedRule>
CompiledStyleSheet::matched_rules(const StyleNode& node, const ContainerSizeSource* containers,
                                  std::string_view pseudo_element) const {
    // A copy of the scratch list: the caller owns it, whatever this sheet matches next.
    return matched_rules_scoped(node, containers, pseudo_element, nullptr, false, false);
}

const std::vector<CompiledStyleSheet::MatchedRule>& CompiledStyleSheet::matched_rules_scoped(
    const StyleNode& node, const ContainerSizeSource* containers, std::string_view pseudo_element,
    const StyleNode* host, bool outer_only, bool include_starting) const {
    std::vector<MatchedRule>& matched = matched_scratch_;
    matched.clear();
    // The selector matches and the rules they name go into reused buffers, so a style pass does not
    // allocate per node (security review finding P3).
    index_.match(node, match_scratch_, pseudo_element, host);
    // Grows once to fit every candidate, not as a doubling sequence (1, 2, 4, ...).
    matched.reserve(match_scratch_.size());
    for (const SelectorMatch& match : match_scratch_) {
        if (match.value >= rules_.size()) {
            continue;
        }
        const CompiledRule& rule = rules_[match.value];
        if (!include_starting && rule.starting_style) {
            continue;
        }
        // Outside a boundary, only theme-origin declarations (custom-property tokens) and
        // `::part()` selectors cross (ADR-141 section 3).
        if (outer_only && !rule.part_crossing && rule.origin != Origin::Theme) {
            continue;
        }
        // The user-agent sheet describes the built-in elements. A component whose name happens to
        // be `Button` or `Text` is the author's own element, so a bare `Button { ... }` default
        // must not style its host box (it drew a grey frame around the gallery's buttons).
        if (rule.origin == Origin::UserAgent && node.component_host) {
            continue;
        }
        if (!rule.containers.empty()) {
            const bool applies = containers != nullptr &&
                                 std::all_of(rule.containers.begin(), rule.containers.end(),
                                             [&](const ContainerQuery& query) {
                                                 ContainerSize size;
                                                 return containers->find(node, query.name, size) &&
                                                        evaluate(query, size);
                                             });
            if (!applies) {
                continue;
            }
        }
        // `@scope` is a filter on top of the selector (issue #622): the rule applies only when the
        // node is inside every enclosing region. It adds no cascade key component, so a scoped rule
        // still resolves by specificity and then source order like an unscoped one.
        if (!std::all_of(rule.scopes.begin(), rule.scopes.end(),
                         [&](const ScopeRegion& region) { return in_scope(region, node); })) {
            continue;
        }
        matched.push_back(MatchedRule{&rule, match.specificity});
    }
    return matched;
}

void CompiledStyleSheet::add_to_cascade(const StyleNode& node, CascadeTable& cascade,
                                        const ContainerSizeSource* containers) const {
    // One implementation of "which rules apply": the inspector reads the same list, so a rule it
    // names is a rule the cascade used.
    // Sheet-local typed payloads index that sheet's tables. A cascade combines sheets (the
    // user-agent sheet and an author sheet, attached sheets); keep the first sheet's table space
    // and add later sheets' declarations as text so no payload index is read against another
    // sheet's table (ADR-085 slice 7e).
    const auto& cascade_tables = cascade.typed_tables();
    const bool same_tables =
        cascade_tables == nullptr || cascade_tables.get() == typed_tables_.get();
    if (cascade_tables == nullptr) {
        cascade.set_typed_tables(typed_tables_);
    }
    cascade.set_typed_tokens(&typed_tokens_);
    const bool keep_typed = typed_tables_ != nullptr && same_tables;
    for (const MatchedRule& match :
         matched_rules_scoped(node, containers, {}, nullptr, false, false)) {
        std::uint64_t source_order = match.rule->source_order;
        cascade.add_declarations(match.rule->declarations, match.rule->origin, match.specificity,
                                 source_order, match.rule->layer, keep_typed);
    }
    add_host_display(node, cascade);
}

} // namespace tessera::ui::style
