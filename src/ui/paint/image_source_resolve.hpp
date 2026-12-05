// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/image_draw.hpp"
#include "tessera/ui/paint/image_media.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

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
    bool invalid_media = false;
};

// Resolves the node's `sources` list against `context`. Returns a nullopt view when the node has no
// responsive list (a single `asset`); otherwise `scratch.candidates` holds the resolved list
// (`media_matches` per the current snapshot, `count` set). The selection itself is
// `paint_image_content`'s, made from this same scratch, so the cache key and the emitted draw
// cannot disagree about which candidate is current.
[[nodiscard]] inline std::optional<ImageSourceCandidate*>
resolve_image_sources(const Node& node, ImageMediaQueryCache* cache,
                      const style::MediaContext& context, ImageSourceScratch& scratch) {
    scratch.count = 0;
    scratch.invalid_media = false;
    const auto& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Image || !data->image.sources.has_value()) {
        return std::nullopt;
    }
    const paint::ResponseSources& list = *data->image.sources;
    if (list.empty()) {
        return std::nullopt;
    }
    scratch.count = list.size();
    for (std::size_t index = 0; index < scratch.count; ++index) {
        scratch.candidates[index] = list.data()[index];
        bool invalid = false;
        resolve_image_source_media(scratch.candidates[index], cache, context, invalid);
        scratch.invalid_media = scratch.invalid_media || invalid;
    }
    return scratch.candidates;
}

} // namespace tessera::ui::paint::detail
