// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/image_draw.hpp"
#include "tessera/ui/paint/image_media.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// The per-node step that turns an `Image`'s authored candidate list into a concrete selection
// (#1299 decisions 4 and 5), shared by the paint cache's key construction and `paint_image_content`
// so both see the same answer.
//
// **Why a separate header.** The cache key needs the *identity* of the selected candidate (which
// asset, which media) to know whether a replay is still valid; the paint path needs the resolved
// candidates the sink walks as its fallback chain. Computing both in one place keeps the two from
// disagreeing, and it keeps the resolution out of `paint_image.cpp`, which is at its size budget.
namespace tessera::ui::paint::detail {

// The scratch a resolution is written into. `PassState` owns one instance reused for every node of
// one paint, so the per-node work allocates nothing after the first frame. The scratch is a full
// candidate array (not just the answers) because the selector and the sink both read the resolved
// candidates, and a candidate is small enough that copying one list per node is cheaper than
// threading two parallel arrays through both.
struct ImageSourceScratch {
    paint::ImageSourceCandidate candidates[paint::kMaxImageSources];
    std::size_t count = 0;
    // The layout width each priority group's `w` descriptors are measured against: the group's
    // authored `sizes` resolved against the snapshot (`image_sizes_width`), else the paint box
    // width, which the paint step supplies because only it knows the content box. Indexed by
    // `candidate.group`; a plain `srcSet` uses `group_layout_px[0]` alone. A group with no usable
    // `sizes` reads the content box, so the paint step fills every group with the box width when
    // `has_sizes` is false for it.
    float group_layout_px[paint::kMaxImageSourceGroups];
    std::uint8_t group_count = 0;
    bool has_sizes = false; // any group carries an authored `sizes`
    bool invalid_media = false;
};

// Resolves the node's `sources` list against `context`. Returns a nullopt view when the node has no
// responsive list (a single `asset`); otherwise `scratch.candidates` holds the resolved list
// (`media_matches` per the current snapshot, `count` set), and `scratch.group_layout_px[g]` is the
// width group `g`'s `w` descriptors are measured against: the group's authored `sizes` resolved
// against the snapshot, else `display_px` (the paint box). The selection itself is
// `paint_image_content`'s, made from this same scratch, so the cache key and the emitted draw
// cannot disagree about which candidate is current.
[[nodiscard]] inline std::optional<ImageSourceCandidate*>
resolve_image_sources(const Node& node, ImageMediaQueryCache* cache,
                      const style::MediaContext& context, float display_px,
                      ImageSourceScratch& scratch) {
    scratch.count = 0;
    scratch.group_count = 0;
    scratch.has_sizes = false;
    scratch.invalid_media = false;
    for (float& width : scratch.group_layout_px) {
        width = 0.0f;
    }
    const auto& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Image || !data->image().sources.has_value()) {
        return std::nullopt;
    }
    const paint::ResponseSources& list = *data->image().sources;
    if (list.empty()) {
        return std::nullopt;
    }
    scratch.count = list.size();
    bool uses_width[paint::kMaxImageSourceGroups] = {};
    for (std::size_t index = 0; index < scratch.count; ++index) {
        scratch.candidates[index] = list.data()[index];
        bool invalid = false;
        resolve_image_source_media(scratch.candidates[index], cache, context, invalid);
        scratch.invalid_media = scratch.invalid_media || invalid;
        // The group index is authored data; a value past the cap would index the per-group arrays
        // out of bounds, so it clamps to the last group (the compiler rejects one at build time;
        // this is the runtime's defensive floor for a hand-built payload).
        const std::size_t group = std::min<std::size_t>(scratch.candidates[index].group,
                                                        paint::kMaxImageSourceGroups - 1);
        scratch.candidates[index].group = static_cast<std::uint8_t>(group);
        if (group >= scratch.group_count) {
            scratch.group_count = static_cast<std::uint8_t>(group + 1);
        }
        // `sizes` only affects `w` descriptors, so a group's width resolves only for a group with
        // one; a group of pure `x` candidates ignores it exactly as the flat list did.
        uses_width[group] = uses_width[group] || scratch.candidates[index].w != 0;
    }
    const float box = display_px > 0.0f ? display_px : 1.0f;
    // `group_count` is already clamped to the array bound above; the explicit cap lets the
    // compiler prove the index is in range.
    const std::size_t group_limit =
        std::min<std::size_t>(scratch.group_count, paint::kMaxImageSourceGroups);
    for (std::size_t group = 0; group < group_limit; ++group) {
        const std::string_view sizes =
            paint::image_source_group_sizes(list.group_sizes, static_cast<std::uint8_t>(group));
        if (uses_width[group] && !sizes.empty()) {
            scratch.group_layout_px[group] = image_sizes_width(sizes, context, display_px);
            scratch.has_sizes = true;
        } else {
            scratch.group_layout_px[group] = box;
        }
    }
    return scratch.candidates;
}

} // namespace tessera::ui::paint::detail
