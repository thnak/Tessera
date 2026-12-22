// SPDX-License-Identifier: MIT
//
// ThorVG-backed PathRasterizer. This is the only Tessera file allowed to include a ThorVG header;
// the public seam stays free of third-party types (enforced by the configure-time layering gate).
//
// ThorVG v1.1.3 ships CPU, GL and WebGPU engines only - there is no Vulkan engine - so the V1
// production path is: rasterize on the CPU into an RGBA8 buffer here, then upload that buffer
// through the Tessera RHI as a texture.
//
// The initializer runs with zero worker threads, which makes the scheduler run render tasks
// inline on the calling thread: rasterization is then single-threaded and deterministic.

#include "path_validate.hpp"
#include "thorvg_path_rasterizer.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string_view>
#include <thorvg.h>
#include <vector>

namespace tessera::rendering::path {
namespace {

constexpr float kTwoThirds = 2.0f / 3.0f;

[[nodiscard]] bool ok(tvg::Result result) noexcept {
    return result == tvg::Result::Success;
}

[[nodiscard]] tvg::FillRule to_tvg(FillRule rule) noexcept {
    return rule == FillRule::even_odd ? tvg::FillRule::EvenOdd : tvg::FillRule::NonZero;
}

[[nodiscard]] tvg::StrokeCap to_tvg(LineCap cap) noexcept {
    switch (cap) {
    case LineCap::round:
        return tvg::StrokeCap::Round;
    case LineCap::square:
        return tvg::StrokeCap::Square;
    case LineCap::butt:
        break;
    }
    return tvg::StrokeCap::Butt;
}

[[nodiscard]] tvg::StrokeJoin to_tvg(LineJoin join) noexcept {
    switch (join) {
    case LineJoin::round:
        return tvg::StrokeJoin::Round;
    case LineJoin::bevel:
        return tvg::StrokeJoin::Bevel;
    case LineJoin::miter:
        break;
    }
    return tvg::StrokeJoin::Miter;
}

// ThorVG 1.1.3 has no quadratic path command. Promoting a quadratic to a cubic is exact:
//   c1 = from + 2/3 * (control - from)
//   c2 = end  + 2/3 * (control - end)
[[nodiscard]] bool append_quad(tvg::Shape& shape, PointF from, const PathSegment& segment) {
    const PointF c1{from.x + kTwoThirds * (segment.p0.x - from.x),
                    from.y + kTwoThirds * (segment.p0.y - from.y)};
    const PointF c2{segment.p1.x + kTwoThirds * (segment.p0.x - segment.p1.x),
                    segment.p1.y + kTwoThirds * (segment.p0.y - segment.p1.y)};
    return ok(shape.cubicTo(c1.x, c1.y, c2.x, c2.y, segment.p1.x, segment.p1.y));
}

// Translates the seam's segment stream onto a ThorVG shape. The caller has already validated the
// stream, so a failure here is a backend failure rather than a caller error.
[[nodiscard]] bool append_path(tvg::Shape& shape, const Path& path) {
    PointF current;
    bool in_subpath = false;
    for (const PathSegment& segment : path.segments) {
        switch (segment.kind) {
        case SegmentKind::move_to:
            if (!ok(shape.moveTo(segment.p0.x, segment.p0.y))) {
                return false;
            }
            current = segment.p0;
            in_subpath = true;
            break;
        case SegmentKind::line_to:
            if (!in_subpath || !ok(shape.lineTo(segment.p0.x, segment.p0.y))) {
                return false;
            }
            current = segment.p0;
            break;
        case SegmentKind::quad_to:
            if (!in_subpath || !append_quad(shape, current, segment)) {
                return false;
            }
            current = segment.p1;
            break;
        case SegmentKind::cubic_to:
            if (!in_subpath || !ok(shape.cubicTo(segment.p0.x, segment.p0.y, segment.p1.x,
                                                 segment.p1.y, segment.p2.x, segment.p2.y))) {
                return false;
            }
            current = segment.p2;
            break;
        case SegmentKind::close:
            if (!in_subpath || !ok(shape.close())) {
                return false;
            }
            in_subpath = false;
            break;
        }
    }
    return true;
}

[[nodiscard]] tvg::FillSpread to_tvg(GradientSpread spread) noexcept {
    switch (spread) {
    case GradientSpread::reflect:
        return tvg::FillSpread::Reflect;
    case GradientSpread::repeat:
        return tvg::FillSpread::Repeat;
    case GradientSpread::pad:
        break;
    }
    return tvg::FillSpread::Pad;
}

// Builds the ThorVG gradient Fill for a seam GradientPaint. Returns nullptr on failure; otherwise
// ownership passes to the caller (and then to Shape::fill/strokeFill).
[[nodiscard]] tvg::Fill* make_gradient(const GradientPaint& gradient) {
    tvg::Fill* fill = nullptr;
    if (gradient.kind == GradientKind::linear) {
        auto* linear = tvg::LinearGradient::gen();
        if (linear != nullptr &&
            ok(linear->linear(gradient.x1, gradient.y1, gradient.x2, gradient.y2))) {
            fill = linear;
        } else {
            delete linear;
        }
    } else {
        auto* radial = tvg::RadialGradient::gen();
        if (radial != nullptr && ok(radial->radial(gradient.cx, gradient.cy, gradient.r,
                                                   gradient.fx, gradient.fy, gradient.fr))) {
            fill = radial;
        } else {
            delete radial;
        }
    }
    if (fill == nullptr) {
        return nullptr;
    }
    std::vector<tvg::Fill::ColorStop> stops;
    stops.reserve(gradient.stops.size());
    for (const GradientStop& stop : gradient.stops) {
        stops.push_back(tvg::Fill::ColorStop{stop.offset, stop.color.r, stop.color.g, stop.color.b,
                                             stop.color.a});
    }
    const tvg::Matrix matrix{gradient.m[0], gradient.m[1], gradient.m[2],
                             gradient.m[3], gradient.m[4], gradient.m[5],
                             0.0f,          0.0f,          1.0f};
    if (!ok(fill->spread(to_tvg(gradient.spread))) ||
        !ok(fill->colorStops(stops.data(), static_cast<std::uint32_t>(stops.size()))) ||
        !ok(fill->transform(matrix))) {
        delete fill;
        return nullptr;
    }
    return fill;
}

[[nodiscard]] bool apply_gradient(tvg::Shape& shape, const GradientPaint& gradient, bool stroke) {
    tvg::Fill* fill = make_gradient(gradient);
    if (fill == nullptr) {
        return false;
    }
    const tvg::Result result = stroke ? shape.strokeFill(fill) : shape.fill(fill);
    if (!ok(result)) {
        delete fill; // the shape takes ownership only on success
        return false;
    }
    return true;
}

[[nodiscard]] bool apply_paint(tvg::Shape& shape, const PaintStyle& paint) {
    if (paint.fill_gradient.has_value()) {
        if (!apply_gradient(shape, *paint.fill_gradient, false)) {
            return false;
        }
    } else if (paint.fill.has_value()) {
        const Rgba8& color = *paint.fill;
        if (!ok(shape.fill(color.r, color.g, color.b, color.a))) {
            return false;
        }
    }
    if (paint.stroke.has_value()) {
        const StrokeStyle& stroke = *paint.stroke;
        if (!ok(shape.strokeWidth(stroke.width))) {
            return false;
        }
        if (paint.stroke_gradient.has_value()) {
            if (!apply_gradient(shape, *paint.stroke_gradient, true)) {
                return false;
            }
        } else if (!ok(shape.strokeFill(stroke.color.r, stroke.color.g, stroke.color.b,
                                        stroke.color.a))) {
            return false;
        }
        if (!ok(shape.strokeCap(to_tvg(stroke.cap))) ||
            !ok(shape.strokeJoin(to_tvg(stroke.join))) ||
            !ok(shape.strokeMiterlimit(stroke.miter_limit))) {
            return false;
        }
        if (!stroke.dash.empty()) {
            // SVG 2 section 13.5.3: an odd dash list repeats once to an even one. A list whose
            // lengths are all zero paints solid, the same rule the GPU encoder applies.
            std::vector<float> pattern = stroke.dash;
            if (pattern.size() % 2U == 1U) {
                const std::size_t count = pattern.size();
                for (std::size_t i = 0; i < count; ++i) {
                    pattern.push_back(pattern[i]);
                }
            }
            float total = 0.0f;
            for (const float length : pattern) {
                total += length;
            }
            if (total > 0.0f &&
                !ok(shape.strokeDash(pattern.data(), static_cast<std::uint32_t>(pattern.size()),
                                     stroke.dash_offset))) {
                return false;
            }
        }
    }
    return true;
}

// ThorVG composites over a premultiplied surface and un-premultiplies the whole of it when it is
// done, but the seam's target is straight alpha and keeps what earlier calls drew. So the pixels
// that are neither opaque nor clear are premultiplied first; without this each further call over a
// translucent target un-premultiplies it once more and its colours saturate. The product rounds up
// because ThorVG's division truncates: the pair is then exact, and many calls do not drift.
void premultiply(const RasterTarget& target) noexcept {
    for (std::uint32_t y = 0; y < target.height; ++y) {
        std::uint8_t* row =
            target.pixels.data() + static_cast<std::size_t>(y) * target.stride_bytes;
        for (std::uint32_t x = 0; x < target.width; ++x) {
            std::uint8_t* pixel = row + static_cast<std::size_t>(x) * 4U;
            const std::uint32_t alpha = pixel[3];
            if (alpha == 255U) {
                continue;
            }
            for (int channel = 0; channel < 3; ++channel) {
                pixel[channel] = static_cast<std::uint8_t>((pixel[channel] * alpha + 254U) / 255U);
            }
        }
    }
}

class ThorVgPathRasterizer final : public PathRasterizer {
public:
    ThorVgPathRasterizer() noexcept
        : initialized_(tvg::Initializer::init(0) == tvg::Result::Success) {}

    ~ThorVgPathRasterizer() override {
        if (initialized_) {
            static_cast<void>(tvg::Initializer::term());
        }
    }

    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "thorvg-cpu";
    }

    [[nodiscard]] std::expected<RasterStats, RasterError>
    rasterize(std::span<const PathShape> shapes, const RasterTarget& target) override {
        if (!initialized_) {
            return std::unexpected(RasterError::backend_failure);
        }
        if (!target.valid()) {
            return std::unexpected(RasterError::invalid_target);
        }
        for (const PathShape& shape : shapes) {
            if (!validate_path(shape.path)) {
                return std::unexpected(RasterError::invalid_path);
            }
            if (!validate_paint(shape.paint)) {
                return std::unexpected(RasterError::invalid_paint);
            }
        }

        tvg::SwCanvas* canvas = tvg::SwCanvas::gen();
        if (canvas == nullptr) {
            return std::unexpected(RasterError::backend_failure);
        }

        // ABGR8888S is ThorVG's un-premultiplied 32-bit layout: on little-endian hosts the bytes
        // are R,G,B,A, which is exactly the seam's straight-alpha RGBA8 contract.
        auto* pixels = reinterpret_cast<std::uint32_t*>(target.pixels.data());
        premultiply(target);
        auto outcome = [&]() -> std::expected<RasterStats, RasterError> {
            if (!ok(canvas->target(pixels, target.stride_bytes / 4U, target.width, target.height,
                                   tvg::ColorSpace::ABGR8888S))) {
                return std::unexpected(RasterError::backend_failure);
            }

            std::uint32_t count = 0;
            for (const PathShape& input : shapes) {
                ++count;
                if (!input.paint.fill.has_value() && !input.paint.fill_gradient.has_value() &&
                    !input.paint.stroke.has_value()) {
                    continue;
                }
                tvg::Shape* shape = tvg::Shape::gen();
                if (shape == nullptr) {
                    return std::unexpected(RasterError::backend_failure);
                }
                // A successful add() transfers ownership to the canvas, so only a shape that was
                // not added may be released here.
                if (!append_path(*shape, input.path) || !apply_paint(*shape, input.paint) ||
                    !ok(shape->fillRule(to_tvg(input.path.fill_rule))) || !ok(canvas->add(shape))) {
                    static_cast<void>(tvg::Paint::rel(shape));
                    return std::unexpected(RasterError::backend_failure);
                }
            }

            if (!ok(canvas->draw()) || !ok(canvas->sync())) {
                return std::unexpected(RasterError::backend_failure);
            }
            return RasterStats{count};
        }();

        // The canvas owns every shape added to it, so deleting it releases the paints too.
        delete canvas;
        return outcome;
    }

private:
    bool initialized_ = false;
};

} // namespace

std::unique_ptr<PathRasterizer> make_thorvg_path_rasterizer() {
    return std::make_unique<ThorVgPathRasterizer>();
}

} // namespace tessera::rendering::path
