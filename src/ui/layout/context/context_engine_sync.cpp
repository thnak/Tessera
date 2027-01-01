// SPDX-License-Identifier: MIT

#include "context/context_engine.hpp"
#include "context/style_fill.hpp"
#include "context/style_math.hpp"
#include "context/style_resolve.hpp"
#include "context_engine_internal.hpp"
#include "layout_style.hpp"
#include "tessera/ui/style/computed/grid_style.hpp"
#include "tessera/ui/style/computed/layout_digest.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::layout::ctx {

namespace {

LayoutViewport element_viewport(const LayoutViewport& base, const LayoutInput& input) {
    LayoutViewport out = base;
    if (const auto typed = input.style.effective_typed(style::PropertyId::FontSize);
        typed && typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px &&
        typed->as_float() > 0.0f) {
        out.font_size = typed->as_float();
    }
    out.container = input.container_units();
    return out;
}

ContextKind kind_of(const LayoutInput& input, DisplayKind display) {
    switch (display) {
    case DisplayKind::Hidden:
        return ContextKind::Hidden;
    case DisplayKind::Grid:
        return ContextKind::Grid;
    case DisplayKind::GridLanes:
        return ContextKind::GridLanes;
    case DisplayKind::Table:
        return ContextKind::Table;
    case DisplayKind::Contents:
        return ContextKind::Flex;
    case DisplayKind::Block:
    case DisplayKind::Flex:
        break;
    }
    // The resolved style's `sizes_to_content` is exactly `field-sizing: content`, read here
    // without resolving the whole style (the sync's clean-path gate).
    const bool sizes_to_content =
        detail::is_property_keyword(input.style, style::PropertyId::FieldSizing, "content");
    if ((!input.text().empty() || sizes_to_content) && input.children.empty()) {
        return ContextKind::Leaf;
    }
    return display == DisplayKind::Block ? ContextKind::Block : ContextKind::Flex;
}

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

std::uint64_t float_bits(float value) noexcept {
    return std::bit_cast<std::uint32_t>(value);
}

std::uint64_t mix_inherited(std::uint64_t digest, const ContentsForwarding& inherited) noexcept {
    for (const ContentsForwarding::MarginEdge& edge : inherited.margin) {
        digest = mix(digest, static_cast<std::uint64_t>(edge.kind));
        digest = mix(digest, float_bits(edge.value));
    }
    digest = mix(digest, inherited.has_grow ? 1ULL : 0ULL);
    digest = mix(digest, float_bits(inherited.grow));
    digest = mix(digest, inherited.has_shrink ? 1ULL : 0ULL);
    digest = mix(digest, float_bits(inherited.shrink));
    return digest;
}

// The value compared across passes for the signature skip: the host's subtree signature (which
// covers the subtree's computed styles, shape, text and the viewport) plus the inputs that come
// from the parent rather than the subtree (the fill rule and the forwarded contents values).
std::uint64_t subtree_digest_for(const LayoutInput& input, const ContentsForwarding& inherited,
                                 ParentFill fill) noexcept {
    std::uint64_t digest = mix(input.subtree_signature, static_cast<std::uint64_t>(fill));
    digest = mix_inherited(digest, inherited);
    return digest == 0 ? 1 : digest;
}

std::uint64_t style_digest_for(const LayoutInput& input, ContextKind kind,
                               const ContentsForwarding& inherited, ParentFill fill,
                               const LayoutViewport& viewport) noexcept {
    std::uint64_t digest = style::layout_digest(input.style);
    const ContainerUnits units = input.container_units();
    digest = mix(digest, (units.valid ? 1ULL : 0ULL) + (units.height_valid ? 2ULL : 0ULL));
    digest = mix(digest, float_bits(units.width));
    digest = mix(digest, float_bits(units.height));
    digest = mix(digest, static_cast<std::uint64_t>(kind));
    digest = mix(digest, static_cast<std::uint64_t>(fill));
    digest = mix_inherited(digest, inherited);
    // Viewport units and the page rule resolve against the viewport, which the computed style's
    // digest cannot see, so the viewport is part of this digest too.
    digest = mix(digest, float_bits(viewport.width));
    digest = mix(digest, float_bits(viewport.height));
    digest = mix(digest, float_bits(viewport.font_size));
    digest = mix(digest, float_bits(viewport.dpi_scale));
    return digest == 0 ? 1 : digest;
}

void apply_root_page(ResolvedStyle& style, float viewport_height) {
    // layout_block_fill.cpp: apply_block_auto_margin_fill(root, true).
    const auto margin_zero_or_unset = [](const Length& length) {
        return length.kind == Length::Kind::Invalid ||
               (length.kind == Length::Kind::Points && length.value == 0.0f);
    };
    if (style.position != Position::Absolute && style.width.is_auto()) {
        const bool any_auto = style.margin.left.is_auto() || style.margin.right.is_auto() ||
                              style.max_width.is_points();
        const bool others_zero =
            (style.margin.left.is_auto() || margin_zero_or_unset(style.margin.left)) &&
            (style.margin.right.is_auto() || margin_zero_or_unset(style.margin.right));
        float insets = 0.0f;
        bool horizontal_ok = true;
        for (const Length* padding : {&style.padding.left, &style.padding.right}) {
            if (padding->is_percent()) {
                horizontal_ok = false;
                break;
            }
            if (padding->is_points()) {
                insets += std::max(0.0f, padding->value);
            }
        }
        if (horizontal_ok) {
            insets += style_math::border_value(style, style_math::PhysicalEdge::Left) +
                      style_math::border_value(style, style_math::PhysicalEdge::Right);
        }
        if (any_auto && others_zero && horizontal_ok) {
            if (style.box_sizing == BoxSizing::ContentBox) {
                if (style.max_width.is_points()) {
                    style.max_width.value += insets;
                }
                if (style.min_width.is_points()) {
                    style.min_width.value += insets;
                }
                style.box_sizing = BoxSizing::BorderBox;
            }
            style.width = Length::percent(100.0f);
        }
    }
    // layout_block_fill.cpp: apply_root_min_height(root, available_height).
    if (style.height.is_auto() && style.min_height.kind == Length::Kind::Invalid) {
        float taken = 0.0f;
        for (const Length* margin : {&style.margin.top, &style.margin.bottom}) {
            if (margin->is_points()) {
                taken += margin->value;
            }
        }
        if (style.box_sizing == BoxSizing::ContentBox) {
            for (const Length* padding : {&style.padding.top, &style.padding.bottom}) {
                if (padding->is_points()) {
                    taken += padding->value;
                }
            }
            taken += style_math::border_value(style, style_math::PhysicalEdge::Top) +
                     style_math::border_value(style, style_math::PhysicalEdge::Bottom);
        }
        style.min_height = Length::points(std::max(0.0f, viewport_height - taken));
    }
}

bool sync_text(LayoutNode& node, const LayoutInput& input, bool refresh_style) {
    bool changed = refresh_style;
    if (!changed) {
        if (node.text != input.text() || node.text_runs != input.text_runs() ||
            node.text_feature_runs != input.text_feature_runs() ||
            node.text_indent_q != input.text_indent_q() || node.text_wrap != input.text_wrap()) {
            changed = true;
        }
        if (input.has_text_features()) {
            changed =
                changed || !node.text_features_set || node.text_features != input.text_features();
        } else {
            changed = changed || node.text_features_set;
        }
    }
    if (!changed) {
        return false;
    }
    node.text = input.text();
    node.text_style = text::text_style_from(input.style);
    node.text_style.size_runs = input.text_runs();
    node.text_style.feature_runs = input.text_feature_runs();
    if (input.has_text_features()) {
        node.text_style.features = input.text_features();
    }
    node.text_style.first_line_indent = input.text_indent_px();
    node.text_runs = input.text_runs();
    node.text_feature_runs = input.text_feature_runs();
    node.text_features = input.has_text_features() ? input.text_features() : text::FontFeaturesId{};
    node.text_features_set = input.has_text_features();
    node.text_indent_q = input.text_indent_q();
    node.text_wrap = input.text_wrap();
    return true;
}

LayoutNode* sync_node(SyncScope& scope, const LayoutInput& input, const LayoutViewport& base,
                      const ContentsForwarding& inherited, ParentFill fill, bool is_root) {
    if (scope.failed) {
        return nullptr;
    }
    LayoutTree& tree = scope.tree;
    LayoutNode* node = tree.find(input.id);
    bool created = false;
    if (node != nullptr) {
        if (node->sync_pass == scope.pass) {
            scope.failed = true; // two input nodes share one id
            return nullptr;
        }
    } else {
        node = tree.create(input.id);
        if (node == nullptr) {
            scope.failed = true;
            return nullptr;
        }
        created = true;
    }
    node->sync_pass = scope.pass;

    // The retained-tree signature skip: the caller vouches (via the layout-input signature) that
    // nothing under this input differs in any field layout reads from what this subtree was last
    // synced from, so the whole walk below would find nothing to do.
    const std::uint64_t subtree_digest = subtree_digest_for(input, inherited, fill);
    if (scope.may_skip && input.subtree_signature != 0 && node->subtree_digest == subtree_digest) {
        return node;
    }
    node->subtree_digest = subtree_digest;

    const LayoutViewport element = element_viewport(base, input);
    const DisplayKind display = resolve_display(input.style);
    const ContextKind kind = kind_of(input, display);
    // The grid context reads the parsed templates and placement values directly; point the node at
    // the input's cached parse for this call, and clear it for nodes that have no grid data.
    const bool has_grid = kind == ContextKind::Grid || kind == ContextKind::GridLanes ||
                          input.style.find(style::PropertyId::GridColumn) != nullptr ||
                          input.style.find(style::PropertyId::GridRow) != nullptr;
    node->grid = has_grid ? &style::grid_parsed_style(input.style) : nullptr;
    // `colspan`/`rowspan` are input fields, not style, and the table part/keywords live in a
    // packed record rather than a resolved field: an edit to either must invalidate the node even
    // when every resolved style field compares equal.
    const auto span16 = [](std::uint32_t value) {
        return static_cast<std::uint16_t>(std::min(value, 0xFFFFU));
    };
    const std::uint16_t col_span = span16(input.col_span());
    const std::uint16_t row_span = span16(input.row_span());
    const ResolvedTableFlags table = resolve_table_flags(input.style);
    // The high nibble of `table_flags` is the box walk's text-fit state; only the keyword bits
    // are the table model's.
    const bool table_changed = node->col_span != col_span || node->row_span != row_span ||
                               node->table_part != table.part ||
                               (node->table_flags & 0x0FU) != table.flags;
    node->col_span = col_span;
    node->row_span = row_span;
    node->table_part = table.part;
    // Keep the packed text-fit bits (4-5) the box walk owns.
    node->table_flags =
        static_cast<std::uint8_t>((table.flags & 0x0FU) | (node->table_flags & 0xF0U));
    // The digest covers every declaration the resolved style projects (the computed style's layout
    // digest, cached on the style), the container context, the parent fill, the forwarded contents
    // values and the viewport. An equal digest means the resolved style would be identical, so a
    // clean node skips `resolve_style` entirely - the gate that keeps a one-text frame O(n) cheap
    // reads rather than O(n) style resolutions.
    const std::uint64_t digest = style_digest_for(input, kind, inherited, fill, base);
    const bool style_changed = created || node->kind != kind || node->style_digest != digest;
    if (style_changed) {
        HeldStyle held;
        bool resolved = false;
        if (scope.style_memo != nullptr) {
            if (const auto found = scope.style_memo->find(digest);
                found != scope.style_memo->end()) {
                held = found->second;
                resolved = true;
            }
        }
        if (!resolved) {
            held.style = resolve_style(input.style, element, inherited, &held.calc);
            apply_parent_fill(held.style, fill);
            if (scope.style_memo != nullptr) {
                scope.style_memo->emplace(digest, held);
            }
        }
        const bool page = scope.viewport.width >= 0.0f && scope.viewport.height >= 0.0f;
        if (is_root && page) {
            apply_root_page(held.style, scope.viewport.height);
        }
        tree.assign_style(*node, kind, held.style, digest);
        tree.set_calc_hold(*node, held.calc);
    }
    const bool text_changed = sync_text(*node, input, style_changed);
    if ((text_changed || table_changed) && !style_changed) {
        tree.invalidate(*node);
    }

    ContentsForwarding child_inherited;
    if (node->style.contents) {
        child_inherited = forward_contents(input.style, element, inherited);
    }
    // The rule this node imposes on its children: a block parent fills and never shrinks them
    // (`layout_block_fill.cpp`); a stretching column flex container undoes size containment.
    const ParentFill child_fill = parent_fill_of(display, node->style);
    // A child arriving from another parent is a move (a `display: contents` host disappearing, a
    // row leaving a wrapper). Detach it; the reconcile below adopts it. If the old parent still
    // lists it, the same-pass duplicate check fails the sync and the caller rebuilds, so a node
    // can never end up under two parents.
    for (const LayoutInput& child_input : input.children) {
        LayoutNode* const existing = tree.find(child_input.id);
        if (existing != nullptr && existing->parent != nullptr && existing->parent != node) {
            tree.detach(*existing);
        }
    }
    // The children go on the shared stack above the ancestors' entries; every recursive call pops
    // back to where it started, so this node's children end up contiguous from `mark`.
    std::vector<LayoutNode*> local;
    std::vector<LayoutNode*>& desired =
        scope.children_scratch != nullptr ? *scope.children_scratch : local;
    const std::size_t mark = desired.size();
    const auto pop = [&desired, mark] { desired.resize(mark); };
    for (const LayoutInput& child_input : input.children) {
        LayoutNode* const child =
            sync_node(scope, child_input, base, child_inherited, child_fill, /*is_root=*/false);
        if (scope.failed || child == nullptr) {
            pop();
            return nullptr;
        }
        if (child->parent != nullptr && child->parent != node) {
            scope.failed = true;
            pop();
            return nullptr;
        }
        desired.push_back(child);
    }
    (void)tree.reconcile_children(
        *node, std::span<LayoutNode* const>(desired.data() + mark, desired.size() - mark));
    pop();
    return node;
}

} // namespace

LayoutNode* sync_input(SyncScope& scope) {
    return sync_node(scope, scope.root_input, scope.viewport, ContentsForwarding{},
                     ParentFill::None, true);
}

} // namespace tessera::ui::layout::ctx
