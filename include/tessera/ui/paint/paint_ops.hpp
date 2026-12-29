// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/mask_composite.hpp"
#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/paint/texture_draw.hpp"
#include "tessera/ui/paint/vector_draw.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace tessera::ui::paint {

namespace rhi = tessera::rendering::rhi;

// The payload of one recorded sink call, one alternative per kind (issue #731).
//
// Why a variant and not the flat struct this used to be: the payloads are mutually exclusive by
// kind, so a flat struct paid for all of them at once. `GradientDraw` alone is 704 bytes and the
// radial/conic forms 712 each, which made every op 2376 bytes -- a `FillRect` carried 33 useful
// bytes in 2376. The paint cache charges `ops.capacity() * sizeof(PaintOp)` against a 2 MiB budget
// (paint_cache.cpp `entry_bytes`), so the flat shape held only 104 entries of the configured 256.
//
// The three gradient payloads stay OUT of the variant, referenced by index into
// `PaintRecord::gradients`. A variant holds its largest alternative inline, so putting them in
// would only shrink the op to 864 bytes; the side table is what makes the common op small. A
// gradient is also the rarest kind, so the indirection costs nothing on the hot path.
struct FillRectOp {
    rhi::Rect rect;
    rhi::Color color;
};

struct FillRoundedRectOp {
    rhi::Rect rect;
    rhi::Color color;
    float radius = 0.0f;
};

struct FillRoundedRingOp {
    rhi::Rect rect;
    rhi::Color color;
    float radius = 0.0f;
    float width = 0.0f;
};

struct FillBoxShadowOp {
    rhi::Rect box;
    RoundedClip carve; // the node's border box shaped by its border-radius
    rhi::Color color;
    float radius = 0.0f;
    float sigma = 0.0f;
    bool inset = false; // an inset shadow (issue #612)
};

// A gradient payload, held in `PaintRecord::gradients` rather than inline. The draw's own rect and
// clip are authoritative, exactly as the sink's `GradientDraw` documents.
struct GradientRefOp {
    std::uint32_t index = 0;
};

// The three gradient shapes, one alternative each. They are 704-712 bytes apiece, which is why they
// live in a side table instead of inside `PaintOp`.
using GradientPayload = std::variant<GradientDraw, RadialGradientDraw, ConicGradientDraw>;

struct PushClipOp {
    RoundedClip clip;
};

// One `clip-path` push (#615) by side-table index: a 64-byte record plus vertices cannot ride
// inline.
struct ShapeClipRefOp {
    std::uint32_t index = 0;
};

struct PushTransformOp {
    rhi::Mat3 transform;
};

struct DrawTextOp {
    rhi::Rect rect;
    rhi::Color color;
    float font_size = 0.0f;
    int font_weight = 400;
    text::FontFeaturesId features{};
    std::optional<float> baseline;
    bool lcd = false;
    text::FontFamilyId font_family{};
    std::string text; // the run's UTF-8 bytes
};

// Image-only fields of DrawAssetOp; the vector alternative lives in the same union slot so the op
// stays inside its 112-byte budget.
struct DrawImageAuxOp {
    bool decode_original = false;
    ImageFit fit = ImageFit::Contain; // images only
    ObjectPosition position;          // images only
};

struct DrawAssetAuxOp {
    union {
        DrawImageAuxOp image;
        VectorPaintOverrideData vector;
    };
    DrawAssetAuxOp()
        : image{} {}
    explicit DrawAssetAuxOp(const DrawImageAuxOp& value)
        : image(value) {}
    explicit DrawAssetAuxOp(const VectorPaintOverrideData& value)
        : vector(value) {}
};

// DrawVector and DrawImage share one shape: both carry a borrowed asset name, an optional raster
// size, a scale hint and a tint. `aux` selects the image position/fit fields or the vector CSS
// paint overrides (issue #1883 slice 6) by the op kind; `asset` is owned by the record.
struct DrawAssetOp {
    rhi::Rect rect;
    rhi::Color tint;
    std::uint32_t raster_width = 0;
    std::uint32_t raster_height = 0;
    float scale = 0.0f;
    DrawAssetAuxOp aux;
    std::string asset;
};

// One recorded path draw (issue #1723): the geometry rides in the record's path side table
// (segments are the variable part); everything else is inline here.
struct DrawPathOp {
    rhi::Rect rect;
    rendering::path::FillRule fill_rule = rendering::path::FillRule::non_zero;
    std::optional<rhi::Color> fill;
    std::optional<rhi::Color> stroke_color;
    float stroke_width = 0.0f;
    rendering::path::LineCap stroke_cap = rendering::path::LineCap::butt;
    rendering::path::LineJoin stroke_join = rendering::path::LineJoin::miter;
    float stroke_miter_limit = 4.0f;
    std::uint64_t path_id = 0;
    std::uint32_t path_version = 0;
    std::uint32_t segments_index = 0; // into the path side table
};

struct DrawBackdropOp {
    BackdropDraw draw;
};

struct PushLayerOp {
    LayerDraw layer;
};

struct RetainLayerOp {
    LayerRetention retention;
};

// One recorded sink call. `kind` sits beside the variant: the gradient kinds share one alternative.
struct PaintOp {
    enum class Kind : std::uint8_t {
        FillRect,
        FillRoundedRect,
        FillRoundedRing,
        FillBoxShadow,
        FillLinearGradient,
        FillRadialGradient,
        FillConicGradient,
        PushClip,
        PushShapeClip, // `clip-path`: the payload indexes the shape-clip side table
        PushTransform,
        PushLayer,
        // Recorded only with `record_pops`, right before the layer's PushLayer: a replay asks the
        // sink whether it holds the layer and, if so, skips everything up to the matching PopLayer.
        RetainLayer,
        DrawText,
        DrawPath, // path geometry indexes the path side table
        DrawVector,
        DrawImage,
        DrawBackdrop,
        DrawTexture, // texture borrowed: the owner marks the node dirty when it changes
        // Recorded only by a Recorder built with `record_pops` (the subtree draw list, which must
        // carry its own pops); a per-node record stores pops as flags and never holds these.
        PopClip,
        PopTransform,
        PopLayer,
        // Recorded only with `record_pops`: a masked node paints its mask after its children, which
        // a per-node record cannot hold, so such a node is never per-node recorded and its mask
        // lives in the subtree draw list as Begin, the mask's gradient fills, End (issue #617).
        BeginLayerMask,
        EndLayerMask,
        // A non-add mask layer inside a recorded mask (the operator is the kind, so no payload).
        BeginMaskSubtract,
        BeginMaskIntersect,
        BeginMaskExclude,
        EndMaskLayer,
    };

    using Payload = std::variant<FillRectOp, FillRoundedRectOp, FillRoundedRingOp, FillBoxShadowOp,
                                 GradientRefOp, PushClipOp, ShapeClipRefOp, PushTransformOp,
                                 DrawTextOp, DrawAssetOp, DrawBackdropOp, DrawPathOp, PushLayerOp,
                                 RetainLayerOp, TextureDraw>;

    Kind kind = Kind::FillRect;
    Payload payload = FillRectOp{};
};

} // namespace tessera::ui::paint
