// SPDX-License-Identifier: MIT
//
// Track sizing and item measurement for the grid context (ADR-143 slice 5; a port of
// `grid_tracks.cpp`/`grid_measure.cpp`). Intrinsic sizes come from the items' min- and
// max-content contributions, measured through the dispatcher, then free space goes to `fr` tracks
// and `auto` tracks stretch, exactly as the old-engine subset does.

#include "context/grid_internal.hpp"
#include "tessera/ui/style/query/viewport_units.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <vector>

namespace tessera::ui::layout::ctx::grid_detail {

namespace {

// The track at `index`: the template's own, then `grid-auto-*` cycled over the implicit ones (each
// implicit track is `auto` when the list is empty).
style::GridTrack track_at(const std::vector<style::GridTrack>& explicit_tracks,
                          const std::vector<style::GridTrack>& auto_tracks, std::size_t index) {
    if (index < explicit_tracks.size()) {
        return explicit_tracks[index];
    }
    if (!auto_tracks.empty()) {
        return auto_tracks[(index - explicit_tracks.size()) % auto_tracks.size()];
    }
    const style::GridTrackSize auto_size{style::GridTrackKind::Auto, 0.0f,
                                         style::GridLengthUnit::None};
    return style::GridTrack{auto_size, auto_size};
}

// Grows the spanned tracks toward `target`, sharing the deficit equally among the tracks that are
// still below `limits`. Finite limits are honoured, so `minmax(<length>, <length>)` cannot exceed
// its maximum.
void grow_tracks(std::vector<float>& sizes, const std::vector<bool>& growable,
                 const std::vector<float>& limits, int start, int span, float target) {
    float current = 0.0f;
    for (int i = 0; i < span; ++i) {
        current += sizes[static_cast<std::size_t>(start + i)];
    }
    float deficit = target - current;
    if (deficit <= 0.0f) {
        return;
    }
    for (int pass = 0; pass < span && deficit > 0.0001f; ++pass) {
        int candidates = 0;
        for (int i = 0; i < span; ++i) {
            const auto index = static_cast<std::size_t>(start + i);
            if (growable[index] && sizes[index] < limits[index]) {
                ++candidates;
            }
        }
        if (candidates == 0) {
            return;
        }
        const float share = deficit / static_cast<float>(candidates);
        float grown = 0.0f;
        for (int i = 0; i < span; ++i) {
            const auto index = static_cast<std::size_t>(start + i);
            if (!growable[index] || sizes[index] >= limits[index]) {
                continue;
            }
            const float delta = std::min(share, limits[index] - sizes[index]);
            sizes[index] += delta;
            grown += delta;
        }
        if (grown <= 0.0f) {
            return;
        }
        deficit -= grown;
    }
}

bool grid_unit_viewport(style::GridLengthUnit unit, style::ViewportSize& size,
                        style::ViewportAxis& axis) {
    switch (unit) {
    case style::GridLengthUnit::Vw:
        size = style::ViewportSize::Default;
        axis = style::ViewportAxis::Width;
        return true;
    case style::GridLengthUnit::Vh:
        size = style::ViewportSize::Default;
        axis = style::ViewportAxis::Height;
        return true;
    case style::GridLengthUnit::Vmin:
        size = style::ViewportSize::Default;
        axis = style::ViewportAxis::Min;
        return true;
    case style::GridLengthUnit::Vmax:
        size = style::ViewportSize::Default;
        axis = style::ViewportAxis::Max;
        return true;
    case style::GridLengthUnit::Svw:
        size = style::ViewportSize::Small;
        axis = style::ViewportAxis::Width;
        return true;
    case style::GridLengthUnit::Svh:
        size = style::ViewportSize::Small;
        axis = style::ViewportAxis::Height;
        return true;
    case style::GridLengthUnit::Svmin:
        size = style::ViewportSize::Small;
        axis = style::ViewportAxis::Min;
        return true;
    case style::GridLengthUnit::Svmax:
        size = style::ViewportSize::Small;
        axis = style::ViewportAxis::Max;
        return true;
    case style::GridLengthUnit::Lvw:
        size = style::ViewportSize::Large;
        axis = style::ViewportAxis::Width;
        return true;
    case style::GridLengthUnit::Lvh:
        size = style::ViewportSize::Large;
        axis = style::ViewportAxis::Height;
        return true;
    case style::GridLengthUnit::Lvmin:
        size = style::ViewportSize::Large;
        axis = style::ViewportAxis::Min;
        return true;
    case style::GridLengthUnit::Lvmax:
        size = style::ViewportSize::Large;
        axis = style::ViewportAxis::Max;
        return true;
    case style::GridLengthUnit::Dvw:
        size = style::ViewportSize::Dynamic;
        axis = style::ViewportAxis::Width;
        return true;
    case style::GridLengthUnit::Dvh:
        size = style::ViewportSize::Dynamic;
        axis = style::ViewportAxis::Height;
        return true;
    case style::GridLengthUnit::Dvmin:
        size = style::ViewportSize::Dynamic;
        axis = style::ViewportAxis::Min;
        return true;
    case style::GridLengthUnit::Dvmax:
        size = style::ViewportSize::Dynamic;
        axis = style::ViewportAxis::Max;
        return true;
    case style::GridLengthUnit::None:
    case style::GridLengthUnit::Px:
    case style::GridLengthUnit::Rem:
    case style::GridLengthUnit::Em:
    case style::GridLengthUnit::Pt:
        break;
    }
    return false;
}

} // namespace

float GridLayout::resolve_length(const style::GridTrackSize& size) const {
    switch (size.unit) {
    case style::GridLengthUnit::Px:
    case style::GridLengthUnit::None:
        return size.value;
    case style::GridLengthUnit::Rem:
    case style::GridLengthUnit::Em:
        return size.value * 16.0f;
    case style::GridLengthUnit::Pt:
        return size.value * 4.0f / 3.0f;
    default:
        break;
    }
    style::ViewportSize viewport_size = style::ViewportSize::Default;
    style::ViewportAxis axis = style::ViewportAxis::Width;
    if (!grid_unit_viewport(size.unit, viewport_size, axis)) {
        return size.value;
    }
    const Size viewport = tree_.viewport();
    style::ViewportUnits units;
    units.width = viewport.width;
    units.height = viewport.height;
    return static_cast<float>(style::resolve_viewport_length(
        style::ViewportLength{viewport_size, axis, size.value}, units));
}

float GridLayout::resolve_breadth(const style::GridTrackSize& size, float container_size,
                                  bool definite, bool& content_based, bool& flexible) const {
    content_based = false;
    flexible = false;
    switch (size.kind) {
    case style::GridTrackKind::Fixed:
        return resolve_length(size);
    case style::GridTrackKind::Percent:
        if (!definite) {
            content_based = true;
            return 0.0f;
        }
        return container_size * size.value / 100.0f;
    case style::GridTrackKind::Fr:
        flexible = true;
        return 0.0f;
    case style::GridTrackKind::Auto:
    case style::GridTrackKind::MinContent:
    case style::GridTrackKind::MaxContent:
    case style::GridTrackKind::FitContent:
        content_based = true;
        return 0.0f;
    }
    return 0.0f;
}

float GridLayout::resolve_gap(const Length& gap, float percent_base) const {
    if (gap.is_points()) {
        return gap.value;
    }
    if (gap.is_percent() && percent_base > 0.0f) {
        return style_math::edge_resolved(gap, percent_base, 0.0f);
    }
    return 0.0f;
}

bool GridLayout::has_definite_size(const LayoutNode& item, style_math::Dimension dimension) const {
    if (dimension == style_math::Dimension::Width && item.style.contains_inline_auto) {
        return false;
    }
    if (dimension == style_math::Dimension::Height && item.style.contains_block_auto) {
        return false;
    }
    const Length& value =
        dimension == style_math::Dimension::Width ? item.style.width : item.style.height;
    return value.is_points() || value.is_percent();
}

float GridLayout::contribution(const Item& item, bool is_column, bool maximum) const {
    if (is_column) {
        const float size = maximum ? item.max_content_width : item.min_content_width;
        return size + item.margin_left + item.margin_right;
    }
    return item.max_content_height + item.margin_top + item.margin_bottom;
}

void GridLayout::size_axis(Axis& axis, float container_size, bool definite, bool is_column,
                           GridContentAlign content_align, bool use_item_contributions) {
    const int count = std::max(axis.count, 1);
    const auto size = static_cast<std::size_t>(count);
    axis.base.assign(size, 0.0f);
    axis.growth_limit.assign(size, kInfinity);
    axis.fit_limit.assign(size, kInfinity);
    axis.fr.assign(size, 0.0f);
    axis.content_based.assign(size, false);
    axis.auto_max.assign(size, false);
    axis.offsets.assign(size, 0.0f);
    axis.needs_content = false;

    for (int i = 0; i < count; ++i) {
        const auto index = static_cast<std::size_t>(i);
        const style::GridTrack track = track_at(axis.explicit_tracks, axis.auto_tracks, index);
        bool min_content = false;
        bool min_flex = false;
        const float base =
            resolve_breadth(track.min, container_size, definite, min_content, min_flex);
        bool max_content = false;
        bool max_flex = false;
        const float limit =
            resolve_breadth(track.max, container_size, definite, max_content, max_flex);
        axis.base[index] = base;
        if (max_flex) {
            axis.fr[index] = track.max.value;
            axis.growth_limit[index] = kInfinity;
        } else if (max_content) {
            axis.growth_limit[index] = base;
        } else {
            axis.growth_limit[index] = std::max(limit, base);
        }
        axis.content_based[index] = min_content || max_content;
        axis.auto_max[index] = track.max.kind == style::GridTrackKind::Auto;
        if (track.max.kind == style::GridTrackKind::FitContent) {
            if (track.max.unit != style::GridLengthUnit::None) {
                axis.fit_limit[index] = resolve_length(track.max);
            } else if (definite) {
                axis.fit_limit[index] = container_size * track.max.value / 100.0f;
            }
        }
        axis.needs_content = axis.needs_content || axis.content_based[index];
    }

    const std::vector<float> unlimited(size, kInfinity);
    // Grid lanes pass `false`: the lane widths come from the track list alone, so each item is
    // measured once (after the widths are known) at its lane's width.
    if (use_item_contributions) {
        for (const Item& item : items_) {
            const int start = (is_column ? item.column_start : item.row_start) - 1;
            const int span = is_column ? item.column_span : item.row_span;
            if (start < 0 || start + span > count) {
                continue;
            }
            grow_tracks(axis.base, axis.content_based, unlimited, start, span,
                        contribution(item, is_column, false));
            grow_tracks(axis.growth_limit, axis.content_based, unlimited, start, span,
                        contribution(item, is_column, true));
        }
    }
    for (int i = 0; i < count; ++i) {
        const auto index = static_cast<std::size_t>(i);
        axis.growth_limit[index] =
            std::max(std::min(axis.growth_limit[index], axis.fit_limit[index]), axis.base[index]);
    }

    // Maximize tracks: distribute free space to the non-flexible tracks up to their growth limits.
    float used = axis.gap * static_cast<float>(count - 1);
    for (const float value : axis.base) {
        used += value;
    }
    if (definite && container_size > used) {
        float remaining = container_size - used;
        for (int guard = 0; guard < count && remaining > 0.001f; ++guard) {
            int growable = 0;
            for (int i = 0; i < count; ++i) {
                const auto index = static_cast<std::size_t>(i);
                if (axis.fr[index] == 0.0f && axis.base[index] < axis.growth_limit[index]) {
                    ++growable;
                }
            }
            if (growable == 0) {
                break;
            }
            const float share = remaining / static_cast<float>(growable);
            float grown = 0.0f;
            for (int i = 0; i < count; ++i) {
                const auto index = static_cast<std::size_t>(i);
                if (axis.fr[index] != 0.0f || axis.base[index] >= axis.growth_limit[index]) {
                    continue;
                }
                const float delta = std::min(share, axis.growth_limit[index] - axis.base[index]);
                axis.base[index] += delta;
                grown += delta;
            }
            if (grown <= 0.0f) {
                break;
            }
            remaining -= grown;
        }
    }

    bool any_flex = false;
    for (const float value : axis.fr) {
        any_flex = any_flex || value > 0.0f;
    }
    if (definite && any_flex) {
        std::vector<bool> flexible(size, false);
        for (int i = 0; i < count; ++i) {
            flexible[static_cast<std::size_t>(i)] = axis.fr[static_cast<std::size_t>(i)] > 0.0f;
        }
        const float available_for_tracks =
            container_size - axis.gap * static_cast<float>(count - 1);
        for (int guard = 0; guard < count; ++guard) {
            float flex_sum = 0.0f;
            float fixed_size = 0.0f;
            for (int i = 0; i < count; ++i) {
                const auto index = static_cast<std::size_t>(i);
                if (flexible[index]) {
                    flex_sum += axis.fr[index];
                } else {
                    fixed_size += axis.base[index];
                }
            }
            if (flex_sum <= 0.0f) {
                break;
            }
            const float fr_size = (available_for_tracks - fixed_size) / flex_sum;
            bool clamped = false;
            for (int i = 0; i < count; ++i) {
                const auto index = static_cast<std::size_t>(i);
                if (flexible[index] && axis.base[index] > fr_size * axis.fr[index]) {
                    flexible[index] = false;
                    clamped = true;
                }
            }
            if (!clamped) {
                for (int i = 0; i < count; ++i) {
                    const auto index = static_cast<std::size_t>(i);
                    if (flexible[index]) {
                        axis.base[index] = std::max(axis.base[index], fr_size * axis.fr[index]);
                    }
                }
                break;
            }
        }
    }

    if (definite && content_align == GridContentAlign::Stretch) {
        used = axis.gap * static_cast<float>(count - 1);
        for (const float value : axis.base) {
            used += value;
        }
        if (container_size > used) {
            int stretchable = 0;
            for (int i = 0; i < count; ++i) {
                const auto index = static_cast<std::size_t>(i);
                if (axis.auto_max[index] && axis.fr[index] == 0.0f) {
                    ++stretchable;
                }
            }
            if (stretchable > 0) {
                const float share = (container_size - used) / static_cast<float>(stretchable);
                for (int i = 0; i < count; ++i) {
                    const auto index = static_cast<std::size_t>(i);
                    if (axis.auto_max[index] && axis.fr[index] == 0.0f) {
                        axis.base[index] += share;
                    }
                }
            }
        }
    }

    float total = axis.gap * static_cast<float>(count - 1);
    for (const float value : axis.base) {
        total += value;
    }
    axis.total = total;

    const float available = definite ? container_size : total;
    const float leftover = std::max(0.0f, available - total);
    float offset = 0.0f;
    float extra_gap = 0.0f;
    switch (content_align) {
    case GridContentAlign::Start:
    case GridContentAlign::Stretch:
        break;
    case GridContentAlign::End:
        offset = leftover;
        break;
    case GridContentAlign::Center:
        offset = leftover / 2.0f;
        break;
    case GridContentAlign::SpaceBetween:
        extra_gap = count > 1 ? leftover / static_cast<float>(count - 1) : 0.0f;
        break;
    case GridContentAlign::SpaceAround:
        extra_gap = leftover / static_cast<float>(count);
        offset = extra_gap / 2.0f;
        break;
    case GridContentAlign::SpaceEvenly:
        extra_gap = leftover / static_cast<float>(count + 1);
        offset = extra_gap;
        break;
    }
    axis.step = axis.gap + extra_gap;
    for (int i = 0; i < count; ++i) {
        const auto index = static_cast<std::size_t>(i);
        axis.offsets[index] = offset;
        offset += axis.base[index] + axis.step;
    }
}

} // namespace tessera::ui::layout::ctx::grid_detail
