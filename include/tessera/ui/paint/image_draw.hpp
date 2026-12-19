// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/image_load.hpp"
#include "tessera/ui/paint/image_source.hpp"
#include "tessera/ui/paint/remote_image.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace tessera::ui::paint {

namespace rhi = tessera::rendering::rhi;

// CSS `object-fit` for an image draw (`Image fit=` / `img object-fit`): how the decoded raster is
// placed in `rect`. `Contain` is the pre-fit behaviour (the whole image, aspect preserved, fitted
// inside the box). The sink maps each to a dest box plus a uv sub-rectangle of the decoded texture.
enum class ImageFit : std::uint8_t {
    Contain,
    Cover,
    Fill,
    None,
    ScaleDown, // CSS `object-fit: scale-down`: None when the intrinsic size fits, else Contain
};

// CSS `object-position` (issue #1311): where the content sits in the box along one axis, as
// `free_space * fraction + px`, `free_space` being the box extent minus the placed content's
// (negative when the content overflows). `50%` is {0.5, 0}, `left` {0, 0}, `right 10px` {1, -10}.
struct ObjectPositionAxis {
    float fraction = 0.5f;
    float px = 0.0f;
};
struct ObjectPosition {
    ObjectPositionAxis x;
    ObjectPositionAxis y;
};

// One resolved raster-image draw emitted by the paint pass (D12, #1299). Fields mirror VectorDraw:
// `rect` is the node's padded content box in absolute device pixels, `asset` is a borrowed
// embedded-asset name, raster size/scale select the upload extent (0 = content box x sink device
// scale), and `tint` already includes node and payload opacity.
//
// Split out of paint_sink.hpp (one primary type per header, and the header was at its size budget):
// paint_sink.hpp re-includes this, so every existing `ImageDraw` include site is unchanged.
struct ImageDraw {
    rhi::Rect rect;
    std::string_view asset;
    std::uint32_t raster_width = 0;
    std::uint32_t raster_height = 0;
    float scale = 0.0f;
    rhi::Color tint{1.0f, 1.0f, 1.0f, 1.0f};
    bool decode_original =
        false; // decode at source size (zoom/edit); default is display size x DPR
    // How the decoded raster maps into `rect` (CSS `object-fit`). `Contain` is the default and
    // matches the pre-fit contract. The placement itself (`image_fit.hpp`) is resolved by the sink
    // from the decoded extent, so no aspect field is carried here.
    ImageFit fit = ImageFit::Contain;
    // An explicit normalized uv sub-rectangle of the decoded texture to sample into `rect`
    // (ADR-135 slice 17; the flow-figure pattern fill tiles clipped cells with it). When set it
    // overrides the `fit` placement's uv: the caller, not the fit, owns the crop. Empty means the
    // historical fit-derived placement. A sink that cannot honour a crop (no uv path) degrades to
    // drawing the whole texture into `rect`, like every other optional draw field.
    std::optional<rhi::Rect> uv;
    // `object-position`, in the draw's own pixel space; the initial value centres the content.
    ObjectPosition position;
    // Responsive candidates (#1299 decision 5). When non-empty, `asset` is the candidate the paint
    // pass selected and the sink, if that one fails to load or decode, walks the remaining matching
    // candidates in order (`next_image_source_after`) before giving up. Empty (the default) means
    // `asset` is the whole list -- the pre-#1299 path. Borrowed: valid for the draw call only.
    std::span<const ImageSourceCandidate> sources;
    // Outcome sink (#1358): when set, the sink reports once per draw whether a candidate painted
    // (and which) or the whole chain failed. Borrowed; the paint pass copies it from the node.
    ImageLoadObserver* load_observer = nullptr;
    // Network sources (#1300): the node's handle, which resolves an `https://` candidate to its
    // encoded bytes or to pending/failed. Null for a node with no network source; a network
    // candidate on a draw without a handle fails. Borrowed for the draw call.
    RemoteImageHandle* remote = nullptr;
    // What shows while no candidate has painted (pending, or the chain failed): an embedded asset
    // when set, else the colour when set, else nothing (the node's own background shows through).
    std::optional<rhi::Color> placeholder;
    std::string_view placeholder_asset;
};

} // namespace tessera::ui::paint
