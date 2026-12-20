// SPDX-License-Identifier: MIT
//
// SVG stroke dashing on the path seam (issue #1322): `StrokeStyle::dash`/`dash_offset` validate,
// reach the GPU encoder (odd lists repeat, an all-zero list is solid), and rasterize as alternating
// on/off runs on the ThorVG backend. The GPU-side phase rewrite itself is covered by
// `gpu_path_encoder_tests`; this file pins the model contract and the CPU pixels.

#include "tessera/rendering/path/gpu_path_encoder.hpp"
#include "tessera/rendering/path/gpu_path_scene.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <vector>

namespace {

namespace path = tessera::rendering::path;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "path_dash: " << message << "\n";
    }
    return condition;
}

path::PathShape dashed_line(std::vector<float> dash, float offset) {
    path::PathShape shape;
    shape.path.segments = {
        {path::SegmentKind::move_to, {4.0f, 16.0f}, {}, {}},
        {path::SegmentKind::line_to, {60.0f, 16.0f}, {}, {}},
    };
    path::StrokeStyle stroke;
    stroke.color = path::Rgba8{0, 0, 0, 255};
    stroke.width = 4.0f;
    stroke.cap = path::LineCap::butt;
    stroke.dash = std::move(dash);
    stroke.dash_offset = offset;
    shape.paint.stroke = stroke;
    return shape;
}

bool expect_invalid_paint(path::PathRasterizer& rasterizer, const path::PathShape& shape,
                          std::uint32_t width, std::uint32_t height, const char* message) {
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4U, 255);
    path::RasterTarget target;
    target.pixels = pixels;
    target.width = width;
    target.height = height;
    target.stride_bytes = width * 4U;
    const auto result = rasterizer.rasterize(std::span<const path::PathShape>(&shape, 1), target);
    return expect(!result.has_value() && result.error() == path::RasterError::invalid_paint,
                  message);
}

bool validation() {
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (rasterizer == nullptr) {
        tessera::testing::out() << "path_dash: skipped paint validation (no ThorVG rasterizer)\n";
        return true;
    }
    const path::PathShape negative = dashed_line({8.0f, -1.0f}, 0.0f);
    bool ok =
        expect_invalid_paint(*rasterizer, negative, 64, 32, "a negative dash length is rejected");
    path::PathShape infinite = dashed_line({8.0f, 1.0f}, 0.0f);
    infinite.paint.stroke->dash_offset = std::numeric_limits<float>::infinity();
    ok = expect_invalid_paint(*rasterizer, infinite, 64, 32,
                              "a non-finite dash offset is rejected") &&
         ok;
    return ok;
}

bool encoder() {
    path::PathShape source = dashed_line({8.0f, 3.0f, 4.0f}, 5.0f); // odd: repeats to six entries
    const path::GpuPathScene scene =
        path::gpu_scene_from_shapes(std::span<const path::PathShape>(&source, 1));
    bool ok = expect(scene.shapes.size() == 1, "the stroked line yields one GPU shape") &&
              expect(scene.shapes[0].dash.size() == 3 && scene.shapes[0].dash_offset == 5.0f,
                     "the authored dash list and phase reach the GPU scene");
    auto encoded = path::encode_gpu_scene(scene, 64, 32);
    ok = expect(encoded.has_value() && !encoded->dashes.empty(),
                "the encoder writes a dash record") &&
         ok;
    if (!encoded.has_value()) {
        return false;
    }
    // The record carries the normalized even count (three entries repeat to six).
    const std::uint32_t count = encoded->dashes[0];
    ok = expect(count == 6U, "an odd dash list repeats to an even count") && ok;
    ok = expect(encoded->dash_base.size() == 1 && encoded->dash_base[0] == 5.0f,
                "the base phase is the authored offset") &&
         ok;

    // A phase rewrite changes the record, not the geometry.
    const std::size_t segs_before = encoded->segs.size();
    const float phase = 2.0f;
    path::write_dash_offsets(*encoded, std::span<const float>(&phase, 1));
    ok = expect(encoded->segs.size() == segs_before && !encoded->dashes.empty(),
                "a dash phase rewrite leaves the encoded geometry untouched") &&
         ok;
    return ok;
}

bool cpu_raster() {
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (rasterizer == nullptr) {
        tessera::testing::out() << "path_dash: skipped CPU pixels (no ThorVG rasterizer)\n";
        return true;
    }
    constexpr std::uint32_t kWidth = 64;
    constexpr std::uint32_t kHeight = 32;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(kWidth) * kHeight * 4U, 255);
    path::RasterTarget target;
    target.pixels = pixels;
    target.width = kWidth;
    target.height = kHeight;
    target.stride_bytes = kWidth * 4U;
    const path::PathShape shape = dashed_line({8.0f, 8.0f}, 0.0f);
    const auto stats = rasterizer->rasterize(std::span<const path::PathShape>(&shape, 1), target);
    if (!expect(stats.has_value(), "the dashed stroke rasterizes")) {
        return false;
    }
    // Walk the center row and require both an inked run and a gap: a solid stroke would ink every
    // column from 4 to 60.
    bool inked = false;
    bool gap = false;
    for (std::uint32_t x = 6; x < 58; ++x) {
        const std::uint8_t red = pixels[(static_cast<std::size_t>(16) * kWidth + x) * 4U];
        inked = inked || red < 64U;
        gap = gap || red > 192U;
    }
    return expect(inked && gap, "the dash paints alternating on and off runs");
}

} // namespace

int main() {
    bool ok = validation() && encoder() && cpu_raster();
    if (!ok) {
        tessera::testing::err() << "path_dash: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "path_dash: ok\n";
    return 0;
}
