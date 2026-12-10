// SPDX-License-Identifier: MIT

#include "icon_render.hpp"

#include "tessera/harness/image_compare.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/path/path_scale.hpp"
#include "tessera/rendering/path/svg_loader.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::identity {
namespace {

namespace path = tessera::rendering::path;

std::string load_error(path::SvgError error) {
    switch (error) {
    case path::SvgError::invalid_argument:
        return "the SVG is empty";
    case path::SvgError::input_too_large:
        return "the SVG is larger than 1 MiB";
    case path::SvgError::malformed:
        return "the SVG could not be parsed";
    case path::SvgError::unsupported:
        return "the SVG uses content the static icon subset does not render (text, images, "
               "filters, gradients, clips, masks or animation); draw the mark with solid "
               "shapes";
    case path::SvgError::limit_exceeded:
        return "the SVG exceeds the shape, depth or segment limits of the static icon subset";
    case path::SvgError::backend_unavailable:
        return "this build has no SVG rasterizer";
    case path::SvgError::backend_failure:
        return "the SVG rasterizer failed";
    }
    return "the SVG could not be loaded";
}

} // namespace

bool render_available() noexcept {
    return path::svg_backend_available() && path::path_backend_available(path::PathBackend::thorvg);
}

std::expected<std::string, std::string> render_svg_png(std::string_view svg, std::uint32_t size) {
    if (!render_available()) {
        return std::unexpected("this build has no SVG rasterizer");
    }
    const std::span<const char> bytes(svg.data(), svg.size());
    std::expected<path::SvgDocument, path::SvgError> document = path::load_svg(bytes);
    if (!document) {
        return std::unexpected(load_error(document.error()));
    }
    const std::unique_ptr<path::PathRasterizer> rasterizer =
        path::make_path_rasterizer(path::PathBackend::thorvg);
    if (!rasterizer || size == 0 || document->width == 0) {
        return std::unexpected("the SVG rasterizer could not be created");
    }
    // The document is square (checked from its root size before rendering), so one scale maps its
    // authored units to the target pixels; scale_path_shapes bakes the scale into the geometry.
    const float scale = static_cast<float>(size) / static_cast<float>(document->width);
    const std::vector<path::PathShape> scaled = path::scale_path_shapes(document->shapes, scale);
    const std::vector<path::PathShape>& shapes = scaled.empty() ? document->shapes : scaled;

    harness::RgbaImage image;
    image.width = size;
    image.height = size;
    image.rgba.assign(static_cast<std::size_t>(size) * size * 4U, 0U);
    path::RasterTarget target;
    target.pixels = std::span<std::uint8_t>(image.rgba);
    target.width = size;
    target.height = size;
    target.stride_bytes = size * 4U;
    if (!rasterizer->rasterize(shapes, target)) {
        return std::unexpected("the SVG could not be rasterized");
    }
    std::expected<std::string, harness::ImageError> png = harness::encode_png(image);
    if (!png) {
        return std::unexpected("the PNG encoder failed: " + png.error().message);
    }
    return std::move(*png);
}

} // namespace tessera::identity
