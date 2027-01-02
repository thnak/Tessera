// SPDX-License-Identifier: MIT
//
// Combining compiled sheets and appending prepared sheets (split out of compiled_stylesheet.cpp so
// that file stays under the source-size gate).

#include "selector/selector_locality.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "values/typed_tables_internal.hpp"

#include <algorithm>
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

} // namespace

void CompiledStyleSheet::append_sheet(const PreparedStyleSheet& prepared, Origin origin,
                                      bool library) {
    memo_.clear(); // rule indices and the cascade order both change
    // A computed style holds the table it was built on; never extend a table in use.
    if (typed_tables_.use_count() != 1) {
        typed_tables_ = std::make_shared<TypedTables>(*typed_tables_);
    }
    resolve(prepared, origin, library, true);
}

void CompiledStyleSheet::append_sheet(const CompiledStyleSheet& sheet, bool library) {
    if (&sheet == this) {
        return; // a sheet merged into itself would read its own reallocated rule vector
    }
    memo_.clear(); // rule indices and the cascade order both change
    // A computed style holds the table it was built on; never extend a table in use. The old table
    // stays alive through those styles, and remapping below rebuilds this sheet's indices in the
    // fresh copy.
    if (typed_tables_.use_count() != 1) {
        typed_tables_ = std::make_shared<TypedTables>(*typed_tables_);
    }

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
        std::vector<Declaration> declarations = rule.declarations;
        detail::remap_declarations(declarations, sheet.typed_tables(), *typed_tables_);
        rules_.push_back(CompiledRule{.declarations = std::move(declarations),
                                      .source_order = order_base + rule.source_order,
                                      .layer = layer,
                                      .part_crossing = rule.part_crossing,
                                      .containers = rule.containers,
                                      .scopes = rule.scopes,
                                      .starting_style = rule.starting_style,
                                      .origin = rule.origin,
                                      .selector = rule.selector,
                                      .offset = rule.offset,
                                      .source_path = rule.source_path,
                                      .transition_selectors = rule.transition_selectors});
    }
    for (const SelectorIndex::Entry& entry : sheet.index_.entries()) {
        if (entry.value < sheet.rules_.size()) {
            subtree_local_ = subtree_local_ && selector_is_subtree_local(entry.selector);
            index_.add(entry.selector, rule_base + entry.value);
        }
    }
    // Typed theme tokens travel the same way: their payloads are remapped into this sheet's
    // tables; an unmappable entry keeps its text path.
    for (const auto& [name, token] : sheet.typed_tokens_) {
        const ComputedValue remapped =
            detail::remap_typed_value(token.typed, sheet.typed_tables(), *typed_tables_);
        if (remapped.tag != ValueTag::None) {
            typed_tokens_[name] = TypedThemeToken{token.text, remapped};
        }
    }
    for (const KeyframeBlock& block : sheet.keyframes_) {
        // CSS keeps the first definition of a keyframes name in the cascade.
        if (!has_keyframes_named(keyframes_, block.name)) {
            KeyframeBlock adopted = block;
            for (KeyframeStep& step : adopted.steps) {
                detail::remap_declarations(step.declarations, sheet.typed_tables(), *typed_tables_);
            }
            keyframes_.push_back(std::move(adopted));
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
    has_starting_style_ = has_starting_style_ || sheet.has_starting_style();
    next_source_order_ = order_base + sheet.next_source_order_;
}

} // namespace tessera::ui::style
