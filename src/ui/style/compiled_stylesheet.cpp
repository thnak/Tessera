// SPDX-License-Identifier: MIT

#include "scope_resolve.hpp"
#include "selector_locality.hpp"
#include "selector_text.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace tessera::ui::style {
namespace {

bool is_tessera_ui_layer(std::string_view name) {
    return name == "tessera-ui" || name.starts_with("tessera-ui.");
}

bool has_keyframes_named(const std::vector<KeyframeBlock>& blocks, std::string_view name) {
    return std::any_of(blocks.begin(), blocks.end(),
                       [name](const KeyframeBlock& block) { return block.name == name; });
}

// Whether any dimension token of `value` uses a container-query unit. Only the five unit suffixes
// matter; the character after one must end the token, so `cqw` inside an identifier does not
// match. Scanning at compile time is what lets the settle loop open for a sheet that uses `cq*`
// without any `@container` rule (the units still need the read model's per-container size and the
// re-layout on a resize).
bool uses_container_units(std::string_view value) {
    constexpr std::string_view kUnits[] = {"cqw", "cqh", "cqi", "cqb", "cqmin", "cqmax"};
    // CSS units are ASCII case-insensitive; `parse_length` lower-cases the token, so the gate has
    // to see `50CQW` too.
    const auto lower_ascii = [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    };
    for (std::size_t at = 0; at + 2 < value.size(); ++at) {
        if (lower_ascii(value[at]) != 'c' || lower_ascii(value[at + 1]) != 'q') {
            continue;
        }
        for (const std::string_view unit : kUnits) {
            if (value.size() - at < unit.size()) {
                continue;
            }
            bool matches = true;
            for (std::size_t i = 0; i < unit.size(); ++i) {
                if (lower_ascii(value[at + i]) != unit[i]) {
                    matches = false;
                    break;
                }
            }
            if (!matches) {
                continue;
            }
            const std::size_t end = at + unit.size();
            const bool delimiter = end == value.size() || value[end] == ' ' || value[end] == ',' ||
                                   value[end] == ')' || value[end] == '/' || value[end] == '\t';
            if (delimiter) {
                return true;
            }
        }
    }
    return false;
}

bool declarations_use_container_units(const std::vector<Declaration>& declarations) {
    return std::any_of(
        declarations.begin(), declarations.end(),
        [](const Declaration& declaration) { return uses_container_units(declaration.value); });
}

bool declarations_use_counters(const std::vector<Declaration>& declarations) {
    return std::any_of(declarations.begin(), declarations.end(),
                       [](const Declaration& declaration) {
                           const std::string_view property = declaration.property;
                           return property == "counter-reset" || property == "counter-increment" ||
                                  property == "counter-set" || property == "content";
                       });
}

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

CompiledStyleSheet::CompiledStyleSheet(StyleSheet sheet, Origin origin, PropertyRegistry registry,
                                       MediaContext media)
    : origin_(origin),
      registry_(std::move(registry)),
      media_(media) {
    resolve(prepare_stylesheet(sheet, registry_));
}

CompiledStyleSheet::CompiledStyleSheet(const PreparedStyleSheet& prepared, Origin origin,
                                       PropertyRegistry registry, MediaContext media)
    : origin_(origin),
      registry_(std::move(registry)),
      media_(media) {
    resolve(prepared);
}

CompiledStyleSheet::CompiledStyleSheet(std::span<const StylesheetSource> sheets,
                                       PropertyRegistry registry, MediaContext media)
    : registry_(std::move(registry)),
      media_(media) {
    if (!sheets.empty()) {
        origin_ = sheets.back().origin;
    }
    // Library CSS first: `@layer tessera-ui` and its nested layers must take the lowest slots, so
    // every app layer (layered or not) outranks them. Inside each pass the given order is kept,
    // which is the import-graph order of the app sheets.
    for (const bool library : std::array<bool, 2>{true, false}) {
        for (const StylesheetSource& source : sheets) {
            if (source.prepared == nullptr || source.library != library) {
                continue;
            }
            // The rules this source contributes are the tail of `rules_`; stamping the path here is
            // what lets `style.info` name the file a rule's offset is an offset into, without
            // threading a path through `append_sheet`'s signature.
            const std::size_t first = rules_.size();
            append_sheet(*source.prepared, source.origin, source.library);
            for (std::size_t index = first; index < rules_.size(); ++index) {
                rules_[index].source_path = source.path;
            }
        }
    }
}

std::uint32_t CompiledStyleSheet::layer_slot(std::string_view name, std::string_view prefix) {
    std::string key;
    if (!prefix.empty()) {
        key.reserve(prefix.size() + 1 + name.size());
        key.append(prefix);
        key.push_back('.');
    }
    key.append(name);
    const auto found = layer_order_.find(key);
    if (found != layer_order_.end()) {
        return found->second;
    }
    const std::uint32_t slot = next_layer_++;
    layer_order_.emplace(std::move(key), slot);
    return slot;
}

void CompiledStyleSheet::resolve(const PreparedStyleSheet& prepared) {
    constexpr std::uint32_t kUnassigned = UINT32_MAX;
    std::vector<std::uint32_t> layer_ids(prepared.layers.size(), kUnassigned);
    // Layer order follows the first applicable appearance, so a layer that only appears inside a
    // non-matching `@media` never takes a slot.
    const auto assign_layer = [&](std::uint32_t index) {
        if (index >= layer_ids.size()) {
            return kUnlayeredLayer;
        }
        if (layer_ids[index] == kUnassigned) {
            const std::string& name = prepared.layers[index];
            layer_ids[index] = name.empty() ? next_layer_++ : layer_slot(name, {});
        }
        return layer_ids[index];
    };

    diagnostics_ = prepared.diagnostics;
    property_registrations_.insert(property_registrations_.end(),
                                   prepared.property_registrations.begin(),
                                   prepared.property_registrations.end());
    for (const PreparedItem& item : prepared.items) {
        const bool applies =
            std::all_of(item.media.begin(), item.media.end(),
                        [&](const MediaQueryList& list) { return evaluate(list, media_); });
        if (!applies) {
            continue;
        }
        switch (item.kind) {
        case PreparedItemKind::Rule: {
            const std::size_t rule_index = rules_.size();
            const std::uint32_t layer =
                item.layer == kUnlayeredLayer ? kUnlayeredLayer : assign_layer(item.layer);
            // The authored selector text is carried when the sheet was prepared from source; a
            // blob-loaded sheet has none, so it is printed back from the parsed list. Either way
            // `style.info` names the rule a developer would recognise.
            std::string selector = item.selector;
            if (selector.empty()) {
                selector = selector_list_text(item.selectors);
            }
            rules_.push_back(CompiledRule{.declarations = item.declarations,
                                          .source_order = next_source_order_,
                                          .layer = layer,
                                          .containers = item.containers,
                                          .scopes = item.scopes,
                                          .origin = origin_,
                                          .selector = std::move(selector),
                                          .offset = item.offset,
                                          .source_path = {}});
            has_container_queries_ = has_container_queries_ || !item.containers.empty();
            has_container_units_ =
                has_container_units_ || declarations_use_container_units(item.declarations);
            has_counter_features_ =
                has_counter_features_ || declarations_use_counters(item.declarations);
            next_source_order_ += item.declarations.size();
            const std::optional<SelectorList> resolved =
                resolve_scope_pseudo(item.selectors, item.scopes);
            const SelectorList& selectors = resolved ? *resolved : item.selectors;
            subtree_local_ = subtree_local_ && selector_list_is_subtree_local(selectors);
            index_.add(selectors, rule_index);
            break;
        }
        case PreparedItemKind::Layer:
            for (const std::uint32_t ref : item.layer_refs) {
                (void)assign_layer(ref);
            }
            break;
        case PreparedItemKind::Container:
            container_queries_.push_back(item.container);
            break;
        case PreparedItemKind::Keyframes:
            // An animated `cq*` value reaches layout through the style overlay, so it needs the
            // same settle-loop gate as a static declaration.
            for (const KeyframeStep& step : item.keyframes.steps) {
                has_container_units_ =
                    has_container_units_ || declarations_use_container_units(step.declarations);
            }
            keyframes_.push_back(item.keyframes);
            break;
        }
    }

    // `@font-feature-values` blocks are resolved as a whole: a family's aliases apply only when
    // every media query enclosing the block holds.
    for (const FontFeatureValuesBlock& block : prepared.font_feature_values) {
        const bool applies =
            std::all_of(block.media.begin(), block.media.end(),
                        [&](const MediaQueryList& list) { return evaluate(list, media_); });
        if (applies) {
            font_feature_values_.add(block);
        }
    }
}

void CompiledStyleSheet::append_sheet(const PreparedStyleSheet& prepared, Origin origin,
                                      bool library) {
    // Resolve into a temporary and merge the resolved form, so the cascade (and the layer remap) is
    // implemented once.
    const CompiledStyleSheet resolved(prepared, origin, registry_, media_);
    append_sheet(resolved, library);
}

void CompiledStyleSheet::append_sheet(const CompiledStyleSheet& sheet, bool library) {
    if (&sheet == this) {
        return; // a sheet merged into itself would read its own reallocated rule vector
    }
    memo_.clear(); // rule indices and the cascade order both change

    // `tessera-ui` itself: the layer unlayered library rules land in and the parent of the
    // library's own named layers. It is created before any of them, so it always sorts below them.
    const std::uint32_t library_base = library ? layer_slot("tessera-ui", {}) : kUnlayeredLayer;

    // Slots are dense and assigned in order, so walking them in ascending order reproduces the
    // source sheet's layer order in the global table. A named layer merges by name (`@layer base`
    // in two sheets is one layer); an anonymous layer keeps its position under a fresh slot.
    std::uint32_t slot_count = 0;
    for (const auto& [name, slot] : sheet.layer_order_) {
        (void)name;
        slot_count = std::max(slot_count, slot + 1);
    }
    for (const CompiledRule& rule : sheet.rules_) {
        if (rule.layer != kUnlayeredLayer) {
            slot_count = std::max(slot_count, rule.layer + 1);
        }
    }
    std::vector<const std::string*> names(slot_count, nullptr);
    for (const auto& [name, slot] : sheet.layer_order_) {
        if (slot < slot_count) {
            names[slot] = &name;
        }
    }
    std::vector<std::uint32_t> remap(slot_count, kUnlayeredLayer);
    for (std::uint32_t slot = 0; slot < slot_count; ++slot) {
        const std::string* name = names[slot];
        if (name == nullptr) {
            remap[slot] = next_layer_++;
        } else if (!library || is_tessera_ui_layer(*name)) {
            // A library sheet may already write its CSS inside `@layer tessera-ui`: keep the name
            // instead of nesting it twice.
            remap[slot] = layer_slot(*name, {});
        } else {
            remap[slot] = layer_slot(*name, "tessera-ui");
        }
    }

    const std::uint64_t order_base = next_source_order_;
    const std::size_t rule_base = rules_.size();
    for (const CompiledRule& rule : sheet.rules_) {
        std::uint32_t layer = rule.layer;
        if (layer != kUnlayeredLayer) {
            layer = layer < remap.size() ? remap[layer] : kUnlayeredLayer;
        } else if (library) {
            layer = library_base;
        }
        rules_.push_back(CompiledRule{.declarations = rule.declarations,
                                      .source_order = order_base + rule.source_order,
                                      .layer = layer,
                                      .containers = rule.containers,
                                      .scopes = rule.scopes,
                                      .origin = rule.origin,
                                      .selector = rule.selector,
                                      .offset = rule.offset,
                                      .source_path = rule.source_path});
    }
    for (const SelectorIndex::Entry& entry : sheet.index_.entries()) {
        if (entry.value < sheet.rules_.size()) {
            subtree_local_ = subtree_local_ && selector_is_subtree_local(entry.selector);
            index_.add(entry.selector, rule_base + entry.value);
        }
    }
    for (const KeyframeBlock& block : sheet.keyframes_) {
        // CSS keeps the first definition of a keyframes name in the cascade.
        if (!has_keyframes_named(keyframes_, block.name)) {
            keyframes_.push_back(block);
        }
    }
    container_queries_.insert(container_queries_.end(), sheet.container_queries_.begin(),
                              sheet.container_queries_.end());
    font_feature_values_.merge(sheet.font_feature_values_);
    diagnostics_.insert(diagnostics_.end(), sheet.diagnostics_.begin(), sheet.diagnostics_.end());
    // A later registration of the same name supersedes an earlier one; keeping both in source
    // order lets the computed-value lookup resolve the override without a deduplicating pass.
    property_registrations_.insert(property_registrations_.end(),
                                   sheet.property_registrations_.begin(),
                                   sheet.property_registrations_.end());
    has_container_queries_ = has_container_queries_ || sheet.has_container_queries_;
    has_container_units_ = has_container_units_ || sheet.has_container_units_;
    has_counter_features_ = has_counter_features_ || sheet.has_counter_features_;
    next_source_order_ = order_base + sheet.next_source_order_;
}

std::vector<CompiledStyleSheet::MatchedRule>
CompiledStyleSheet::matched_rules(const StyleNode& node, const ContainerSizeSource* containers,
                                  std::string_view pseudo_element) const {
    std::vector<MatchedRule> matched;
    // The selector matches go into a reused buffer, so a whole-tree style pass does not allocate
    // one vector per node (security review finding P3).
    index_.match(node, match_scratch_, pseudo_element);
    // One allocation sized for every candidate, not a doubling sequence of them (1, 2, 4, ...).
    matched.reserve(match_scratch_.size());
    for (const SelectorMatch& match : match_scratch_) {
        if (match.value >= rules_.size()) {
            continue;
        }
        const CompiledRule& rule = rules_[match.value];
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
    for (const MatchedRule& match : matched_rules(node, containers)) {
        std::uint64_t source_order = match.rule->source_order;
        cascade.add_declarations(match.rule->declarations, match.rule->origin, match.specificity,
                                 source_order, match.rule->layer);
    }
    add_host_display(node, cascade);
}

std::optional<ComputedStyle>
CompiledStyleSheet::compute_pseudo_element(const StyleNode& node, std::string_view element,
                                           const ComputedStyle& element_style,
                                           const ContainerSizeSource* containers) const {
    if (element.empty()) {
        return std::nullopt;
    }
    const std::vector<MatchedRule> matched = matched_rules(node, containers, element);
    if (matched.empty()) {
        return std::nullopt;
    }
    CascadeTable table;
    for (const MatchedRule& match : matched) {
        std::uint64_t source_order = match.rule->source_order;
        table.add_declarations(match.rule->declarations, match.rule->origin, match.specificity,
                               source_order, match.rule->layer);
    }
    // Not memoised: it is read only while a selection is painted, never once per node per pass.
    return interner_->intern(registry_.compute_with_initial(
        &element_style, table, environment_.get(), &property_registrations_));
}

CascadeTable CompiledStyleSheet::cascade(const StyleNode& node,
                                         const ContainerSizeSource* containers) const {
    CascadeTable table;
    add_to_cascade(node, table, containers);
    return table;
}

ComputedStyle CompiledStyleSheet::compute(const StyleNode& node, const ComputedStyle* parent,
                                          const ContainerSizeSource* containers,
                                          const std::vector<Declaration>* inline_customs) const {
    const bool has_inline = inline_customs != nullptr && !inline_customs->empty();
    // The result depends only on the parent style, the matched rules (with their specificity) and
    // the environment, so equal inputs share one resolve.
    const std::vector<MatchedRule> matched = matched_rules(node, containers);
    memo_items_.clear();
    for (const MatchedRule& match : matched) {
        memo_items_.push_back(
            {static_cast<std::uint32_t>(match.rule - rules_.data()), match.specificity});
    }
    if (node.component_host) {
        // Sentinel: a universal/class selector matches hosts and plain nodes alike, so the matched
        // list alone would share a memo entry (and its `display`) across the two.
        memo_items_.push_back({UINT32_MAX, Specificity{}});
    }
    ++compute_stats_.matches;
    if (const ComputedStyle* hit = has_inline ? nullptr : memo_.find(parent, memo_items_)) {
        ++compute_stats_.memo_hits;
        return *hit;
    }
    CascadeTable table;
    for (const MatchedRule& match : matched) {
        std::uint64_t source_order = match.rule->source_order;
        table.add_declarations(match.rule->declarations, match.rule->origin, match.specificity,
                               source_order, match.rule->layer);
    }
    add_host_display(node, table); // the memo sentinel above keys this declaration
    if (has_inline) {
        // After every rule in source order; the origin already ranks inline above author rules.
        std::uint64_t source_order = std::numeric_limits<std::uint64_t>::max() / 2;
        table.add_declarations(*inline_customs, Origin::Inline, Specificity{}, source_order,
                               kUnlayeredLayer);
    }
    ComputedStyle result = interner_->intern(registry_.compute_with_initial(
        parent, table, environment_.get(), &property_registrations_));
    if (!has_inline) {
        memo_.store(parent, memo_items_, result);
    }
    return result;
}

CompiledStyleSheet compile_stylesheet(std::string_view source, Origin origin,
                                      PropertyRegistry registry, MediaContext media) {
    return CompiledStyleSheet{parse_stylesheet(source), origin, std::move(registry), media};
}

} // namespace tessera::ui::style
