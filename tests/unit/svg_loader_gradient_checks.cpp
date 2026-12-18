// SPDX-License-Identifier: MIT
//
// Gradient paint-server decode checks for the SVG loader (issue #1159): linear/radial gradients,
// objectBoundingBox vs userSpaceOnUse coordinates, spread modes, stops and stop opacity, gradient
// stroking, href inheritance, bounds and deterministic raster output. Split out of
// svg_loader_tests.cpp so each file stays under the source-size limit.

#include "svg_loader_checks.hpp"

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace svg_loader_checks {
namespace {

[[nodiscard]] std::expected<path::SvgDocument, path::SvgError>
load_text(std::string_view text, path::SvgLimits limits = {}) {
    return path::load_svg(std::span<const char>(text.data(), text.size()), limits);
}

[[nodiscard]] std::uint32_t pixel(std::span<const std::uint8_t> pixels, std::uint32_t size,
                                  std::uint32_t x, std::uint32_t y) {
    const std::size_t index = (static_cast<std::size_t>(y) * size + x) * 4U;
    return (static_cast<std::uint32_t>(pixels[index]) << 24U) |
           (static_cast<std::uint32_t>(pixels[index + 1]) << 16U) |
           (static_cast<std::uint32_t>(pixels[index + 2]) << 8U) |
           static_cast<std::uint32_t>(pixels[index + 3]);
}

[[nodiscard]] bool channel_near(std::uint32_t packed, int shift, int expected, int tolerance) {
    const int actual = static_cast<int>((packed >> static_cast<unsigned>(shift)) & 0xFFU);
    return actual >= expected - tolerance && actual <= expected + tolerance;
}

constexpr std::string_view kLinear =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
    "<defs><linearGradient id=\"g\"><stop offset=\"0\" stop-color=\"#ff0000\" "
    "stop-opacity=\"0.5\"/><stop offset=\"1\" stop-color=\"#0000ff\"/></linearGradient></defs>"
    "<rect width=\"8\" height=\"8\" fill=\"url(#g)\"/></svg>";

[[nodiscard]] bool linear_decode_and_raster() {
    const auto document = load_text(kLinear);
    bool ok = expect(document.has_value() && document->shapes.size() == 1,
                     "a linear gradient fill decodes");
    if (!ok) {
        return false;
    }
    const path::PathShape& shape = document->shapes[0];
    ok = expect(shape.paint.fill_gradient.has_value() && !shape.paint.fill.has_value(),
                "the fill is a gradient paint, not a solid color") &&
         ok;
    if (!ok) {
        return ok;
    }
    const path::GradientPaint& gradient = *shape.paint.fill_gradient;
    ok = expect(gradient.kind == path::GradientKind::linear, "the gradient kind is linear") &&
         expect(gradient.stops.size() == 2, "two stops decode") &&
         expect(gradient.stops[0].color.r == 255 && gradient.stops[0].color.g == 0 &&
                    gradient.stops[0].color.b == 0 && gradient.stops[0].color.a >= 126 &&
                    gradient.stops[0].color.a <= 128,
                "the first stop is red at 50% alpha") &&
         expect(gradient.stops[1].color.r == 0 && gradient.stops[1].color.g == 0 &&
                    gradient.stops[1].color.b == 255 && gradient.stops[1].color.a == 255,
                "the second stop is opaque blue") &&
         expect(near(gradient.x1, 0.0f) && near(gradient.y1, 0.0f) && near(gradient.x2, 1.0f) &&
                    near(gradient.y2, 0.0f),
                "objectBoundingBox defaults are 0,0 -> 1,0") &&
         expect(near(gradient.m[0], 8.0f) && near(gradient.m[1], 0.0f) &&
                    near(gradient.m[2], 0.0f) && near(gradient.m[3], 0.0f) &&
                    near(gradient.m[4], 8.0f) && near(gradient.m[5], 0.0f),
                "the bounding box maps the gradient onto the 8x8 shape") &&
         ok;

    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (!expect(rasterizer != nullptr, "ThorVG rasterizer is available")) {
        return false;
    }
    std::vector<std::uint8_t> pixels(8U * 8U * 4U, 0);
    path::RasterTarget target{std::span<std::uint8_t>(pixels), 8, 8, 8 * 4};
    const auto raster = rasterizer->rasterize(std::span<const path::PathShape>(&shape, 1), target);
    ok = expect(raster.has_value(), "a gradient shape rasterizes") && ok;
    if (!raster.has_value()) {
        return ok;
    }
    const std::uint32_t left = pixel(pixels, 8, 1, 4);
    const std::uint32_t right = pixel(pixels, 8, 6, 4);
    // Pixel x=1 spans [1,2], t ~= 1.5/8 = 0.19: the stops blend red (alpha 0.5) toward blue
    // (alpha 1), alpha included. Pixel x=6 spans [6,7], t ~= 6.5/8 = 0.81.
    ok = expect(channel_near(left, 24, 206, 25) && channel_near(left, 16, 0, 25) &&
                    channel_near(left, 8, 45, 25) && channel_near(left, 0, 151, 25),
                "the left sample blends the red stop toward blue (with 50% alpha)") &&
         expect(channel_near(right, 24, 46, 25) && channel_near(right, 16, 0, 25) &&
                    channel_near(right, 8, 206, 25) && channel_near(right, 0, 230, 25),
                "the right sample blends toward the blue stop") &&
         ok;
    return ok;
}

[[nodiscard]] bool radial_user_space_and_spread() {
    constexpr std::string_view kRadial =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<defs><radialGradient id=\"g\" gradientUnits=\"userSpaceOnUse\" cx=\"4\" cy=\"4\" r=\"4\" "
        "spreadMethod=\"repeat\"><stop offset=\"0\" stop-color=\"#00ff00\"/>"
        "<stop offset=\"1\" stop-color=\"#ff00ff\"/></radialGradient></defs>"
        "<circle cx=\"4\" cy=\"4\" r=\"4\" fill=\"url(#g)\"/></svg>";
    const auto document = load_text(kRadial);
    bool ok = expect(document.has_value() && document->shapes.size() == 1 &&
                         document->shapes[0].paint.fill_gradient.has_value(),
                     "a radial userSpaceOnUse gradient decodes");
    if (!ok) {
        return false;
    }
    const path::GradientPaint& gradient = *document->shapes[0].paint.fill_gradient;
    ok = expect(gradient.kind == path::GradientKind::radial &&
                    gradient.spread == path::GradientSpread::repeat,
                "the gradient is radial with spread=repeat") &&
         expect(near(gradient.cx, 4.0f) && near(gradient.cy, 4.0f) && near(gradient.r, 4.0f),
                "userSpaceOnUse coordinates stay in user units") &&
         ok;

    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (!expect(rasterizer != nullptr, "ThorVG rasterizer is available")) {
        return false;
    }
    std::vector<std::uint8_t> pixels(8U * 8U * 4U, 0);
    path::RasterTarget target{std::span<std::uint8_t>(pixels), 8, 8, 8 * 4};
    const auto raster =
        rasterizer->rasterize(std::span<const path::PathShape>(&document->shapes[0], 1), target);
    ok = expect(raster.has_value(), "a radial gradient rasterizes") && ok;
    // No pixel is centred on (4,4): the four nearest pixel centres sit at distance ~0.71, t ~=
    // 0.18.
    const std::uint32_t center = pixel(pixels, 8, 4, 4);
    ok = expect(channel_near(center, 24, 45, 30) && channel_near(center, 16, 209, 30) &&
                    channel_near(center, 8, 45, 30) && channel_near(center, 0, 255, 5),
                "the radial pixel nearest the centre leans strongly toward the start stop") &&
         ok;
    return ok;
}

[[nodiscard]] bool stroke_gradient_and_inheritance() {
    constexpr std::string_view kStroke =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<defs><linearGradient id=\"base\"><stop offset=\"0\" stop-color=\"#ff0000\"/>"
        "<stop offset=\"1\" stop-color=\"#0000ff\"/></linearGradient>"
        "<linearGradient id=\"g\" href=\"#base\" x1=\"0\" y1=\"0\" x2=\"1\" y2=\"1\" "
        "spreadMethod=\"reflect\"/></defs>"
        "<path d=\"M1 1L7 1\" fill=\"none\" stroke=\"url(#g)\" stroke-width=\"3\"/>"
        "</svg>";
    const auto document = load_text(kStroke);
    bool ok = expect(document.has_value() && document->shapes.size() == 1,
                     "a gradient stroke with href inheritance decodes");
    if (!ok) {
        return false;
    }
    const path::PathShape& shape = document->shapes[0];
    ok = expect(shape.paint.stroke.has_value() && shape.paint.stroke_gradient.has_value() &&
                    !shape.paint.fill.has_value() && !shape.paint.fill_gradient.has_value(),
                "the stroke carries a gradient paint and the fill stays none") &&
         expect(shape.paint.stroke_gradient->stops.size() == 2 &&
                    shape.paint.stroke_gradient->spread == path::GradientSpread::reflect,
                "the referenced stops and the local spreadMethod are inherited") &&
         expect(near(shape.paint.stroke_gradient->x2, 1.0f) &&
                    near(shape.paint.stroke_gradient->y2, 1.0f),
                "the local gradient coordinates win over the referenced default") &&
         expect(near(shape.paint.stroke->width, 3.0f), "the stroke width is kept") && ok;
    return ok;
}

[[nodiscard]] bool gradient_bounds_and_determinism() {
    std::string many = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
                       "<defs><linearGradient id=\"g\">";
    for (int i = 0; i < 257; ++i) {
        many += "<stop offset=\"0\" stop-color=\"#000000\"/>";
    }
    many += "</linearGradient></defs><rect width=\"8\" height=\"8\" fill=\"url(#g)\"/></svg>";
    const auto over = load_text(many);
    bool ok = expect(!over.has_value() && over.error() == path::SvgError::limit_exceeded,
                     "more than 256 gradient stops report limit_exceeded");

    const auto first = load_text(kLinear);
    const auto second = load_text(kLinear);
    ok = expect(first.has_value() && second.has_value(), "two gradient loads succeed") &&
         expect(first.has_value() && second.has_value() &&
                    first->shapes.size() == second->shapes.size() &&
                    first->shapes[0].paint.fill_gradient.has_value() &&
                    second->shapes[0].paint.fill_gradient.has_value() &&
                    std::equal(first->shapes[0].paint.fill_gradient->stops.begin(),
                               first->shapes[0].paint.fill_gradient->stops.end(),
                               second->shapes[0].paint.fill_gradient->stops.begin(),
                               [](const path::GradientStop& a, const path::GradientStop& b) {
                                   return a.offset == b.offset && a.color.r == b.color.r &&
                                          a.color.g == b.color.g && a.color.b == b.color.b &&
                                          a.color.a == b.color.a;
                               }),
                "two loads produce identical gradient stops") &&
         ok;

    const path::PathTextureKey base_key =
        path::make_path_texture_key(1, 1, 8, 8, 1000, first->shapes[0]);
    path::PathShape changed = first->shapes[0];
    changed.paint.fill_gradient->stops[1].color.r = 1;
    const path::PathTextureKey changed_key = path::make_path_texture_key(1, 1, 8, 8, 1000, changed);
    ok = expect(base_key.fill.gradient_hash != 0 &&
                    changed_key.fill.gradient_hash != base_key.fill.gradient_hash,
                "the texture key fingerprints a gradient paint") &&
         ok;
    return ok;
}

} // namespace

bool gradients() {
    bool ok = true;
    ok = linear_decode_and_raster() && ok;
    ok = radial_user_space_and_spread() && ok;
    ok = stroke_gradient_and_inheritance() && ok;
    ok = gradient_bounds_and_determinism() && ok;
    return ok;
}

} // namespace svg_loader_checks
