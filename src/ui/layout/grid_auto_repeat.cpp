// SPDX-License-Identifier: MIT
//
// `repeat(auto-fill | auto-fit, <track-list>)` for the CSS Grid subset (issue #1305,
// docs/specs/grid-v1.md section 3.4): the repetition count from the container size, and the
// collapse of the repetitions an auto-fit leaves empty.

#include "grid_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace tessera::ui::layout::detail {
namespace {

bool is_definite(const style::GridTrackSize& size) {
    return size.kind == style::GridTrackKind::Fixed || size.kind == style::GridTrackKind::Percent;
}

} // namespace

void GridEngine::expand_auto_repeat(Axis& axis, float container_size, bool definite) {
    const style::GridAutoRepeat& repeat = axis.source.auto_repeat;
    if (!repeat.present) {
        return;
    }
    // CSS Grid 2 section 7.2.3.2: the largest count that does not overflow the container, each
    // track counted at its maximum when that is definite, else at its minimum (an `fr` or `auto`
    // maximum falls back to the minimum; a track with neither counts as zero).
    const auto track_size = [&](const style::GridTrack& track) {
        const style::GridTrackSize& size = is_definite(track.max) ? track.max : track.min;
        if (!is_definite(size)) {
            return 0.0f;
        }
        return size.kind == style::GridTrackKind::Percent ? size.value / 100.0f * container_size
                                                          : resolve_length(size);
    };
    std::size_t reps = 1;
    if (definite && std::isfinite(container_size) && !repeat.pattern.empty()) {
        float repetition = 0.0f;
        for (const style::GridTrack& track : repeat.pattern) {
            repetition += track_size(track);
        }
        float others = 0.0f;
        for (const style::GridTrack& track : axis.source.tracks) {
            others += track_size(track);
        }
        const auto pattern_tracks = static_cast<float>(repeat.pattern.size());
        const float fixed_gaps = (static_cast<float>(axis.source.tracks.size()) - 1.0f) * axis.gap;
        const float per_repetition = repetition + pattern_tracks * axis.gap;
        if (per_repetition > 0.0f) {
            // The small bias keeps an exact fit (three 200 px tracks in 600 px) from losing a
            // repetition to float rounding.
            const float fits = (container_size - others - fixed_gaps) / per_repetition + 0.001f;
            reps = fits >= 1.0f ? static_cast<std::size_t>(std::floor(fits)) : 1;
        }
    }
    style::GridTemplate expanded = style::expand_auto_repeat(axis.source, reps);
    axis.repeat_first = repeat.index;
    axis.repeat_count = expanded.tracks.size() - axis.source.tracks.size();
    axis.collapse_empty = repeat.fit;
    axis.explicit_tracks = std::move(expanded.tracks);
    axis.line_names = std::move(expanded.line_names);
    // The explicit grid changed size: re-derive its count and the area lines on the new names.
    parse_areas();
    axis.needs_content = false;
    for (const style::GridTrack& track : axis.explicit_tracks) {
        const auto content = [](const style::GridTrackSize& size) {
            return size.kind == style::GridTrackKind::Auto ||
                   size.kind == style::GridTrackKind::MinContent ||
                   size.kind == style::GridTrackKind::MaxContent ||
                   size.kind == style::GridTrackKind::FitContent;
        };
        axis.needs_content = axis.needs_content || content(track.min) || content(track.max);
    }
}

void GridEngine::collapse_empty_repeats(Axis& axis, bool is_column) {
    if (!axis.collapse_empty || axis.repeat_count == 0) {
        return;
    }
    // A repeated track no item starts in or spans is empty (1-based track numbers).
    std::vector<bool> used(axis.explicit_tracks.size() + 1, false);
    for (const Item& item : items_) {
        const int start = is_column ? item.column_start : item.row_start;
        const int span = is_column ? item.column_span : item.row_span;
        for (int track = start; track < start + span; ++track) {
            if (track >= 1 && static_cast<std::size_t>(track) < used.size()) {
                used[static_cast<std::size_t>(track)] = true;
            }
        }
    }
    std::vector<std::size_t> removed; // 0-based indices, ascending
    for (std::size_t i = axis.repeat_first; i < axis.repeat_first + axis.repeat_count; ++i) {
        if (!used[i + 1]) {
            removed.push_back(i);
        }
    }
    if (removed.empty()) {
        return;
    }
    // Erase from the back so the indices stay valid; a removed track's line names move to the next
    // line, which now starts the track after it.
    for (auto at = removed.rbegin(); at != removed.rend(); ++at) {
        const std::size_t index = *at;
        axis.explicit_tracks.erase(axis.explicit_tracks.begin() +
                                   static_cast<std::ptrdiff_t>(index));
        if (index + 1 < axis.line_names.size()) {
            auto& names = axis.line_names[index];
            auto& next = axis.line_names[index + 1];
            next.insert(next.begin(), names.begin(), names.end());
            axis.line_names.erase(axis.line_names.begin() + static_cast<std::ptrdiff_t>(index));
        }
    }
    for (Item& item : items_) {
        int& start = is_column ? item.column_start : item.row_start;
        int shift = 0;
        for (const std::size_t index : removed) {
            shift += static_cast<int>(index) + 1 < start ? 1 : 0;
        }
        start -= shift;
    }
    axis.explicit_count -= static_cast<int>(removed.size());
    axis.repeat_count -= removed.size();
}

} // namespace tessera::ui::layout::detail
