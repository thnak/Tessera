// SPDX-License-Identifier: MIT

#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "values/typed_tables_internal.hpp"

#include <limits>
#include <utility>
#include <vector>

namespace tessera::ui::style {

ComputedStyle
CompiledStyleSheet::compute_attached(const StyleNode& node, const ComputedStyle* parent,
                                     const ContainerSizeSource* containers,
                                     const std::vector<Declaration>* inline_customs,
                                     std::span<const CompiledStyleSheet* const> attached) const {
    std::vector<AttachedSheet> sheets;
    sheets.reserve(attached.size());
    for (const CompiledStyleSheet* sheet : attached) {
        sheets.push_back(AttachedSheet{sheet, nullptr, false});
    }
    return compute_attached(node, parent, containers, inline_customs,
                            std::span<const AttachedSheet>(sheets));
}

ComputedStyle CompiledStyleSheet::compute_attached(const StyleNode& node,
                                                   const ComputedStyle* parent,
                                                   const ContainerSizeSource* containers,
                                                   const std::vector<Declaration>* inline_customs,
                                                   std::span<const AttachedSheet> attached) const {
    return compute_attached_impl(node, parent, containers, inline_customs, attached, false);
}

ComputedStyle CompiledStyleSheet::compute_attached_starting(
    const StyleNode& node, const ComputedStyle* parent, const ContainerSizeSource* containers,
    const std::vector<Declaration>* inline_customs, std::span<const AttachedSheet> attached) const {
    return compute_attached_impl(node, parent, containers, inline_customs, attached, true);
}

ComputedStyle CompiledStyleSheet::compute_attached_impl(
    const StyleNode& node, const ComputedStyle* parent, const ContainerSizeSource* containers,
    const std::vector<Declaration>* inline_customs, std::span<const AttachedSheet> attached,
    bool include_starting) const {
    ++compute_stats_.matches;
    CascadeTable table;
    table.set_typed_tables(typed_tables_);
    table.set_typed_tokens(&typed_tokens_);
    // Inside an isolation boundary the global sheet is an outer source: only theme-origin
    // declarations and `::part()` selectors cross (ADR-141 section 3).
    for (const MatchedRule& match : matched_rules_scoped(node, containers, {}, nullptr,
                                                         node.inside_boundary, include_starting)) {
        std::uint64_t source_order = match.rule->source_order;
        table.add_declarations(match.rule->declarations, match.rule->origin, match.specificity,
                               source_order, match.rule->layer);
    }
    add_host_display(node, table);

    // Attached rules continue this sheet's source order, one sheet after another, so a later
    // (nearer) attachment wins an otherwise equal key.
    std::uint64_t order_base = next_source_order_;
    for (const AttachedSheet& attachment : attached) {
        const CompiledStyleSheet* sheet = attachment.sheet;
        if (sheet == nullptr) {
            continue;
        }
        // The attached sheet's layer slots in this sheet's table: by name when this sheet has the
        // layer, else after every global layer, keeping the attached sheet's own relative order.
        std::vector<std::uint32_t> layer_map(sheet->next_layer_);
        for (std::uint32_t slot = 0; slot < layer_map.size(); ++slot) {
            layer_map[slot] = next_layer_ + slot;
        }
        for (const auto& [name, slot] : sheet->layer_order_) {
            const auto found = layer_order_.find(name);
            if (found != layer_order_.end() && slot < layer_map.size()) {
                layer_map[slot] = found->second;
            }
        }
        // Typed values index the sheet's own keyword/colour tables. They can be carried into the
        // computed style only when the attached sheet's tables agree with this sheet's; otherwise
        // the raw text entry is kept (the table-ownership join belongs to the consumer slices).
        const bool keep_typed = detail::typed_tables_equal(*typed_tables_, *sheet->typed_tables_);
        for (const MatchedRule& match : sheet->matched_rules_scoped(
                 node, containers, {}, attachment.host, attachment.outer, include_starting)) {
            const std::uint32_t layer =
                match.rule->layer == kUnlayeredLayer || match.rule->layer >= layer_map.size()
                    ? kUnlayeredLayer
                    : layer_map[match.rule->layer];
            std::uint64_t source_order = order_base + match.rule->source_order;
            table.add_declarations(match.rule->declarations, match.rule->origin, match.specificity,
                                   source_order, layer, keep_typed);
        }
        order_base += sheet->next_source_order_;
    }

    if (inline_customs != nullptr && !inline_customs->empty()) {
        std::uint64_t source_order = std::numeric_limits<std::uint64_t>::max() / 2;
        table.add_declarations(*inline_customs, Origin::Inline, Specificity{}, source_order,
                               kUnlayeredLayer);
    }
    return interner_->intern(registry_.compute_with_initial(parent, table, environment_.get(),
                                                            &property_registrations_));
}

} // namespace tessera::ui::style
