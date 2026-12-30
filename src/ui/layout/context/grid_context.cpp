// SPDX-License-Identifier: MIT
//
// The grid context entry, style reading, run order and item positioning (ADR-143 slice 5). A
// native port of `grid_layout.cpp`'s orchestration onto `LayoutNode`; item sizes come from the
// dispatcher, so a nested grid contributes its real intrinsic size (ADR-143 delta D1) and an
// absolutely positioned child is out of flow (delta D2, the dispatcher places it).

#include "context/flex_internal.hpp"
#include "context/grid_context.hpp"
#include "context/grid_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::ui::layout::ctx::grid_detail {

namespace {

using style_math::is_defined;
using style_math::is_undefined;
using style_math::kUndefined;

GridAlign align_from(Align value) {
    switch (value) {
    case Align::FlexStart:
        return GridAlign::Start;
    case Align::FlexEnd:
        return GridAlign::End;
    case Align::Center:
        return GridAlign::Center;
    case Align::Baseline:
        // V1 has no grid item baseline alignment; the old engine falls back to the start edge.
        return GridAlign::Start;
    case Align::Auto:
    case Align::SpaceBetween:
    case Align::SpaceAround:
    case Align::SpaceEvenly:
    case Align::Stretch:
        break;
    }
    return GridAlign::Stretch;
}

GridContentAlign content_align_from(Align value) {
    switch (value) {
    case Align::FlexStart:
        return GridContentAlign::Start;
    case Align::FlexEnd:
        return GridContentAlign::End;
    case Align::Center:
        return GridContentAlign::Center;
    case Align::SpaceBetween:
        return GridContentAlign::SpaceBetween;
    case Align::SpaceAround:
        return GridContentAlign::SpaceAround;
    case Align::SpaceEvenly:
        return GridContentAlign::SpaceEvenly;
    case Align::Auto:
    case Align::Baseline:
    case Align::Stretch:
        break;
    }
    return GridContentAlign::Stretch;
}

// Offset of an item inside its grid area, measured from the area's visual start edge.
float align_offset(GridAlign align, float space, float item_size, bool rtl) {
    const float free = std::max(0.0f, space - item_size);
    switch (align) {
    case GridAlign::Start:
        return rtl ? free : 0.0f;
    case GridAlign::End:
        return rtl ? 0.0f : free;
    case GridAlign::Center:
        return free / 2.0f;
    case GridAlign::Left:
        return 0.0f;
    case GridAlign::Right:
        return free;
    case GridAlign::Stretch:
        return 0.0f;
    }
    return 0.0f;
}

// The point margins a grid item contributes. A percentage margin is not resolved while sizing the
// tracks (the documented V1 behaviour of the old engine); `auto` is zero because the grid engine
// owns the margins.
float item_margin(const Length& length) {
    // Negative margins are allowed and the old engine folds them into the track sizes; only a
    // percentage (unresolved while the tracks are sized) and `auto` collapse to zero.
    return length.is_points() ? length.value : 0.0f;
}

} // namespace

GridLayout::GridLayout(LayoutTree& tree, LayoutNode& node, RunMode mode)
    : tree_(tree),
      node_(node),
      mode_(mode) {
    read_tracks();
    items_.reserve(node_.children.size());
    // Flatten `display: contents` hosts in place and skip out-of-flow children (delta D2); hidden
    // children are not items either, but they are zeroed below so a stale layout is not emitted.
    const auto append_items = [this](auto& self, LayoutNode& parent) -> void {
        for (LayoutNode* const child : parent.children) {
            if (child->is_out_of_flow() || child->kind == ContextKind::Hidden) {
                continue;
            }
            if (child->style.contents) {
                self(self, *child);
                continue;
            }
            Item item;
            item.node = child;
            if (child->grid != nullptr) {
                item.column = child->grid->column;
                item.row = child->grid->row;
            }
            item.justify_self = child->style.justify_self == Align::Auto
                                    ? justify_items_
                                    : align_from(child->style.justify_self);
            item.align_self = child->style.align_self == Align::Auto
                                  ? align_items_
                                  : align_from(child->style.align_self);
            item.width_auto = !has_definite_size(*child, style_math::Dimension::Width);
            item.height_auto = !has_definite_size(*child, style_math::Dimension::Height);
            item.margin_left = item_margin(child->style.margin.left);
            item.margin_top = item_margin(child->style.margin.top);
            item.margin_right = item_margin(child->style.margin.right);
            item.margin_bottom = item_margin(child->style.margin.bottom);
            items_.push_back(item);
        }
    };
    append_items(append_items, node_);
}

void GridLayout::read_tracks() {
    const style::GridParsedStyle& grid = parsed();
    const auto read_axis = [](Axis& axis, const style::GridTemplate& template_value,
                              const style::GridTemplate& auto_parsed) {
        if (template_value.auto_repeat.present) {
            axis.source = template_value;
        }
        axis.explicit_tracks = template_value.tracks;
        axis.line_names = template_value.line_names;
        axis.auto_tracks = auto_parsed.tracks;
    };
    read_axis(columns_, grid.columns, grid.auto_columns);
    read_axis(rows_, grid.rows, grid.auto_rows);
    read_areas();
    rtl_ = node_.style.direction == Direction::Rtl;
    const style::GridAutoFlow& flow = grid.auto_flow;
    column_flow_ = flow.valid && flow.column;
    dense_ = flow.valid && flow.dense;
    justify_items_ = align_from(node_.style.justify_items);
    align_items_ = align_from(node_.style.align_items);
    justify_content_ = content_align_from(node_.style.grid_justify_content);
    align_content_ = content_align_from(node_.style.align_content);
    columns_.needs_content = tracks_need_content(columns_.explicit_tracks);
    rows_.needs_content = tracks_need_content(rows_.explicit_tracks);
}

bool GridLayout::tracks_need_content(const std::vector<style::GridTrack>& tracks) const {
    const auto is_content = [](style::GridTrackKind kind) {
        return kind == style::GridTrackKind::Auto || kind == style::GridTrackKind::MinContent ||
               kind == style::GridTrackKind::MaxContent || kind == style::GridTrackKind::FitContent;
    };
    for (const style::GridTrack& track : tracks) {
        if (is_content(track.min.kind) || is_content(track.max.kind)) {
            return true;
        }
    }
    return false;
}

void GridLayout::run(const ContentBox& content) {
    columns_.gap = resolve_gap(node_.style.column_gap, content.width);
    rows_.gap = resolve_gap(node_.style.row_gap, content.height);
    expand_auto_repeat(columns_, content.width, content.width_definite);
    expand_auto_repeat(rows_, content.height, content.height_definite);
    place_items();
    collapse_empty_repeats(columns_, true);
    collapse_empty_repeats(rows_, false);
    measure_items();
    size_axis(columns_, content.width, content.width_definite, true, justify_content_);
    remeasure_heights_at_column_widths();
    size_axis(rows_, content.height, content.height_definite, false, align_content_);
    content_width_ = columns_.total;
    content_height_ = rows_.total;
    // Track totals are all a measure call needs; positions are written only by a layout pass.
    if (mode_ == RunMode::PerformLayout) {
        position_items(content.width_definite ? content.width : columns_.total);
    }
}

void GridLayout::stretch_rows(float inner_height, float mirror_width) {
    size_axis(rows_, inner_height, true, false, align_content_);
    content_height_ = rows_.total;
    if (mode_ == RunMode::PerformLayout) {
        position_items(mirror_width);
    }
}

void GridLayout::position_items(float mirror_width) {
    const float origin_x = node_.layout.inset_left;
    const float origin_y = node_.layout.inset_top;
    for (Item& item : items_) {
        const int column = item.column_start - 1;
        const int row = item.row_start - 1;
        float cell_width = columns_.step * static_cast<float>(item.column_span - 1);
        for (int i = 0; i < item.column_span; ++i) {
            cell_width += columns_.base[static_cast<std::size_t>(column + i)];
        }
        float cell_height = rows_.step * static_cast<float>(item.row_span - 1);
        for (int i = 0; i < item.row_span; ++i) {
            cell_height += rows_.base[static_cast<std::size_t>(row + i)];
        }

        float cell_x = columns_.offsets[static_cast<std::size_t>(column)];
        const float cell_y = rows_.offsets[static_cast<std::size_t>(row)];
        if (rtl_) {
            cell_x = mirror_width - cell_x - cell_width;
        }

        const float inner_width = std::max(0.0f, cell_width - item.margin_left - item.margin_right);
        const float inner_height =
            std::max(0.0f, cell_height - item.margin_top - item.margin_bottom);

        float available_width = inner_width;
        if (item.justify_self != GridAlign::Stretch && item.width_auto) {
            available_width = std::min(item.max_content_width, inner_width);
        }
        float available_height = inner_height;
        if (item.align_self != GridAlign::Stretch && item.height_auto) {
            available_height = std::min(item.max_content_height, inner_height);
        }

        const ContextOutput placed =
            layout_item(*item.node, available_width, available_height, true);
        item.width = placed.size.width;
        item.height = placed.size.height;
        item.x = cell_x + item.margin_left +
                 align_offset(item.justify_self, inner_width, placed.size.width, rtl_);
        item.y = cell_y + item.margin_top +
                 align_offset(item.align_self, inner_height, placed.size.height, false);
        item.node->layout.position = Point{origin_x + item.x, origin_y + item.y};
    }
}

ContextOutput GridLayout::layout_item(LayoutNode& item, float available_width,
                                      float available_height, bool perform_layout) {
    const float owner_width = available_width;
    const float owner_height = available_height;
    const float reference_width = available_width >= 0.0f ? available_width : kUndefined;
    const float reference_height = available_height >= 0.0f ? available_height : kUndefined;

    // A grid item with size containment is stretched to its area when placed (the old engine
    // undoes the containment zero for an auto inline size once an area width is known).
    const bool undo_containment = item.style.contains_inline_auto && available_width >= 0.0f;
    const Length saved_width = item.style.width;
    if (undo_containment) {
        item.style.width = Length::auto_value();
    }

    ContextInput input;
    input.mode = perform_layout ? RunMode::PerformLayout : RunMode::ComputeSize;
    if (available_width >= 0.0f) {
        input.parent_size.width = available_width;
    }
    if (available_height >= 0.0f) {
        input.parent_size.height = available_height;
    }
    const float definite_width = style_math::resolved_dimension(
        item.style, style_math::Dimension::Width, reference_width, reference_width);
    if (is_defined(definite_width) && definite_width >= 0.0f) {
        input.known.width = definite_width;
        input.avail.width = AvailableSpace::definite(std::max(0.0f, definite_width));
    } else {
        const float max_width = style_math::resolved_max_dimension(
            item.style, style_math::Dimension::Width, reference_width, reference_width);
        if (is_defined(max_width)) {
            input.avail.width = AvailableSpace::definite(std::max(0.0f, max_width));
        } else if (available_width >= 0.0f) {
            input.known.width = available_width;
            input.avail.width = AvailableSpace::definite(std::max(0.0f, available_width));
        } else {
            input.avail.width = AvailableSpace::max_content();
        }
    }
    const float definite_height = style_math::resolved_dimension(
        item.style, style_math::Dimension::Height, reference_height, reference_width);
    if (is_defined(definite_height) && definite_height >= 0.0f) {
        input.known.height = definite_height;
        input.avail.height = AvailableSpace::definite(std::max(0.0f, definite_height));
    } else {
        const float max_height = style_math::resolved_max_dimension(
            item.style, style_math::Dimension::Height, reference_height, reference_width);
        if (is_defined(max_height)) {
            input.avail.height = AvailableSpace::definite(std::max(0.0f, max_height));
        } else if (available_height >= 0.0f) {
            input.known.height = available_height;
            input.avail.height = AvailableSpace::definite(std::max(0.0f, available_height));
        } else {
            input.avail.height = AvailableSpace::max_content();
        }
    }
    if (item.style.aspect_ratio > 0.0f) {
        apply_aspect_ratio(item, available_width, input);
    }
    const ContextOutput out = compute_child_layout(tree_, item, input);
    item.calc_width = out.size.width;
    item.calc_height = out.size.height;
    if (undo_containment) {
        item.style.width = saved_width;
    }
    (void)owner_width;
    (void)owner_height;
    return out;
}

ContextOutput compute_grid(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    using namespace style_math;
    const float owner_width = input.parent_size.width.value_or(kUndefined);
    const float owner_height = input.parent_size.height.value_or(kUndefined);
    resolve_style_edges(node, owner_width);
    const float margin_row = margin_for_axis(node.style, FlexDirection::Row, owner_width);
    const float margin_column = margin_for_axis(node.style, FlexDirection::Column, owner_width);

    float available_width = kUndefined;
    flex_detail::SizingMode width_mode = flex_detail::SizingMode::MaxContent;
    if (input.known.width.has_value()) {
        available_width = *input.known.width + margin_row;
        width_mode = flex_detail::SizingMode::StretchFit;
    } else if (input.avail.width.kind == AvailableSpace::Kind::Definite) {
        available_width = input.avail.width.value;
        width_mode = flex_detail::SizingMode::FitContent;
    }
    float available_height = kUndefined;
    flex_detail::SizingMode height_mode = flex_detail::SizingMode::MaxContent;
    if (input.known.height.has_value()) {
        available_height = *input.known.height + margin_column;
        height_mode = flex_detail::SizingMode::StretchFit;
    } else if (input.avail.height.kind == AvailableSpace::Kind::Definite) {
        available_height = input.avail.height.value;
        height_mode = flex_detail::SizingMode::FitContent;
    }

    const float padding_border_row =
        padding_border_for_dimension(node.style, Dimension::Width, owner_width);
    const float padding_border_column =
        padding_border_for_dimension(node.style, Dimension::Height, owner_width);
    const float inner_width =
        is_defined(available_width)
            ? std::max(0.0f, available_width - margin_row - padding_border_row)
            : kUndefined;
    const float inner_height =
        is_defined(available_height)
            ? std::max(0.0f, available_height - margin_column - padding_border_column)
            : kUndefined;

    ContentBox content;
    content.width_definite = width_mode == flex_detail::SizingMode::StretchFit;
    content.width = content.width_definite ? inner_width : 0.0f;
    content.height_definite = height_mode == flex_detail::SizingMode::StretchFit;
    content.height = content.height_definite ? inner_height : 0.0f;
    if (width_mode == flex_detail::SizingMode::FitContent) {
        content.max_width = std::max(0.0f, inner_width);
    }

    GridLayout layout(tree, node, input.mode);
    layout.run(content);

    // The container's border-box size follows `measureNodeWithMeasureFunc`: an exact axis keeps
    // the available size, a fit-content or max-content axis takes the measured content plus the
    // padding and border, then the style's min/max bounds apply.
    float width = kUndefined;
    if (width_mode == flex_detail::SizingMode::StretchFit) {
        width = bound_axis(node.style, FlexDirection::Row, available_width - margin_row,
                           owner_width, owner_width);
    } else {
        float measured = layout.content_width();
        if (width_mode == flex_detail::SizingMode::FitContent) {
            measured = std::min(measured, content.max_width);
        }
        width = bound_axis(node.style, FlexDirection::Row, measured + padding_border_row,
                           owner_width, owner_width);
    }
    float height = kUndefined;
    if (height_mode == flex_detail::SizingMode::StretchFit) {
        height = bound_axis(node.style, FlexDirection::Column, available_height - margin_column,
                            owner_height, owner_width);
    } else {
        float measured = layout.content_height();
        if (height_mode == flex_detail::SizingMode::FitContent) {
            measured = std::min(measured, std::max(0.0f, inner_height));
        }
        height = bound_axis(node.style, FlexDirection::Column, measured + padding_border_column,
                            owner_height, owner_width);
    }

    // A `min-height` (the page rule's, or an authored one) bounds the border box after the
    // content-sized run; the rows then have to absorb the extra block size, as the second the old
    // engine layout pass did when a measure returned less than the bounded height.
    if (input.mode == RunMode::PerformLayout &&
        height_mode != flex_detail::SizingMode::StretchFit) {
        const float inner = std::max(0.0f, height - padding_border_column);
        if (inner > layout.content_height() + 0.001f) {
            layout.stretch_rows(inner,
                                content.width_definite ? content.width : layout.content_width());
        }
    }

    ContextOutput out;
    out.size = Size{width, height};
    out.content_size = Size{layout.content_width(), layout.content_height()};
    return out;
}

} // namespace tessera::ui::layout::ctx::grid_detail

namespace tessera::ui::layout::ctx {

namespace {

bool fixed_track_kind(style::GridTrackKind kind) noexcept {
    return kind == style::GridTrackKind::Fixed || kind == style::GridTrackKind::Percent ||
           kind == style::GridTrackKind::Fr;
}

bool axis_independent(const style::GridTemplate& tracks,
                      const style::GridTemplate& auto_tracks) noexcept {
    // An auto-repeat's count and the empty repetitions an auto-fit collapses make the keep
    // rule's accounting subtle; refuse it rather than reason about a stable child there.
    if (tracks.auto_repeat.present) {
        return false;
    }
    // Placement may create implicit tracks past the explicit grid; without a `grid-auto-*` list
    // each of those is `auto`, which reads the items' content. A nonempty fixed list makes every
    // implicit track content-independent whatever count placement needs.
    if (auto_tracks.tracks.empty()) {
        return false;
    }
    const auto all_fixed = [](const style::GridTemplate& list) {
        for (const style::GridTrack& track : list.tracks) {
            if (!fixed_track_kind(track.min.kind) || !fixed_track_kind(track.max.kind)) {
                return false;
            }
        }
        return true;
    };
    return all_fixed(tracks) && all_fixed(auto_tracks);
}

} // namespace

ContextOutput compute_grid(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    return grid_detail::compute_grid(tree, node, input);
}

bool can_keep_grid_children(const LayoutNode& node) noexcept {
    if (node.grid == nullptr) {
        return false;
    }
    return axis_independent(node.grid->columns, node.grid->auto_columns) &&
           axis_independent(node.grid->rows, node.grid->auto_rows);
}

} // namespace tessera::ui::layout::ctx
