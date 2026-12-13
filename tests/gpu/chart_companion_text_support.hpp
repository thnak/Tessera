// SPDX-License-Identifier: MIT
//
// Shared helpers of the companion chart text golden test: the image type, shape drawing, the
// readout panel, the ink comparison and the bit-exact golden check.

#pragma once

#include "chart_sankey_support.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_text_font.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_COMPANION_TEXT_GOLDEN_DIR
#error "TESSERA_COMPANION_TEXT_GOLDEN_DIR must point at tests/golden/baseline/chart_companion_text"
#endif

namespace companion_golden {

namespace chart = tessera::ui::chart;
namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;
using tessera::test::sankey::expect;

inline bool update_goldens = false;
inline std::unique_ptr<chart::FontChartTextBackend> g_font;

struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels;
};

inline path::Rgba8 background(bool dark) {
    return dark ? path::Rgba8{18, 22, 30, 255} : path::Rgba8{255, 255, 255, 255};
}

inline void fill_background(Image& image, path::Rgba8 color) {
    for (std::size_t i = 0; i + 3 < image.pixels.size(); i += 4) {
        image.pixels[i] = color.r;
        image.pixels[i + 1] = color.g;
        image.pixels[i + 2] = color.b;
        image.pixels[i + 3] = color.a;
    }
}

inline path::PathShape rect_shape(const Rect& r, std::optional<path::Rgba8> fill,
                                  std::optional<path::StrokeStyle> stroke = std::nullopt) {
    using K = path::SegmentKind;
    path::PathShape shape;
    shape.path.segments = {{K::move_to, {r.x, r.y}, {}, {}},
                           {K::line_to, {r.right(), r.y}, {}, {}},
                           {K::line_to, {r.right(), r.bottom()}, {}, {}},
                           {K::line_to, {r.x, r.bottom()}, {}, {}},
                           {K::close, {}, {}, {}}};
    shape.paint.fill = fill;
    shape.paint.stroke = stroke;
    return shape;
}

inline void rasterize(path::PathRasterizer& rasterizer, Image& image,
                      std::span<const path::PathShape> shapes) {
    const path::RasterTarget target{std::span<std::uint8_t>(image.pixels), image.width,
                                    image.height, image.width * 4U};
    expect(rasterizer.rasterize(shapes, target).has_value(), "shapes rasterize");
}

// The readout panel: a box, then its text.
inline void draw_tooltip(path::PathRasterizer& rasterizer, Image& image,
                         const chart::CompanionTooltip& tip) {
    if (!tip.visible) {
        return;
    }
    path::StrokeStyle border;
    border.color = tip.border;
    border.width = 1.0f;
    const path::PathShape box = rect_shape(tip.box, tip.background, border);
    rasterize(rasterizer, image, std::span<const path::PathShape>(&box, 1));
    chart::draw_chart_text(*g_font, tip.runs, image.pixels, image.width, image.height);
}

// Pixels that differ between two same-size images inside `region`, and outside it.
struct DiffCount {
    std::size_t inside = 0;
    std::size_t outside = 0;
};

inline DiffCount differ(const Image& a, const Image& b, const std::vector<Rect>& regions) {
    DiffCount out;
    for (std::uint32_t y = 0; y < a.height; ++y) {
        for (std::uint32_t x = 0; x < a.width; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * a.width + x) * 4U;
            if (std::equal(a.pixels.begin() + static_cast<std::ptrdiff_t>(i),
                           a.pixels.begin() + static_cast<std::ptrdiff_t>(i) + 4,
                           b.pixels.begin() + static_cast<std::ptrdiff_t>(i))) {
                continue;
            }
            const bool in = std::ranges::any_of(regions, [&](const Rect& r) {
                return static_cast<float>(x) >= r.x && static_cast<float>(x) < r.right() &&
                       static_cast<float>(y) >= r.y && static_cast<float>(y) < r.bottom();
            });
            (in ? out.inside : out.outside) += 1;
        }
    }
    return out;
}

// ---- goldens --------------------------------------------------------------------------------

inline bool check_golden(const std::string& name, const Image& image) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_COMPANION_TEXT_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(image.width),
                                         static_cast<int>(image.height), 4, image.pixels.data(),
                                         static_cast<int>(image.width) * 4);
        tessera::testing::out() << "chart-companion-text-golden: wrote " << baseline.string()
                                << "\n";
        return wrote != 0;
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded =
        stbi_load(baseline.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        tessera::testing::err() << "cannot read baseline " << baseline.string() << "\n";
        return false;
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {image.width, image.height}, image.pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    if (diff.mismatched != 0 || diff.size_mismatch) {
        tessera::testing::err() << name << " differs from the baseline in " << diff.mismatched
                                << " pixels\n";
        return false;
    }
    return true;
}

} // namespace companion_golden
