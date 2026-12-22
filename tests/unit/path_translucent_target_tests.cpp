// SPDX-License-Identifier: MIT
//
// The path seam composites over a caller-owned straight-alpha target (path_rasterizer.hpp). Several
// calls over the same translucent pixels must give what one call with all the shapes gives: the
// Sankey raster draws one ribbon per call over a transparent background.

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace {

namespace path = tessera::rendering::path;

constexpr std::uint32_t kSize = 16;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "path_translucent_target: " << message << "\n";
    }
    return condition;
}

path::PathShape rect(float x0, float x1, path::Rgba8 color) {
    path::PathShape shape;
    shape.path.segments = {
        {path::SegmentKind::move_to, {x0, 0.0f}, {}, {}},
        {path::SegmentKind::line_to, {x1, 0.0f}, {}, {}},
        {path::SegmentKind::line_to, {x1, 16.0f}, {}, {}},
        {path::SegmentKind::line_to, {x0, 16.0f}, {}, {}},
        {path::SegmentKind::close, {}, {}, {}},
    };
    shape.paint.fill = color;
    return shape;
}

bool near(int value, int expected) {
    return value >= expected - 2 && value <= expected + 2;
}

bool draw(path::PathRasterizer& rasterizer, std::vector<std::uint8_t>& pixels,
          std::span<const path::PathShape> shapes) {
    path::RasterTarget target;
    target.pixels = pixels;
    target.width = kSize;
    target.height = kSize;
    target.stride_bytes = kSize * 4U;
    return rasterizer.rasterize(shapes, target).has_value();
}

bool repeated_calls_keep_colours(path::PathRasterizer& rasterizer) {
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(kSize) * kSize * 4U, 0);
    const path::PathShape left = rect(0.0f, 8.0f, {138, 90, 40, 128});
    bool ok = expect(draw(rasterizer, pixels, std::span(&left, 1)), "the first shape draws");
    const std::uint8_t* pixel = pixels.data() + (static_cast<std::size_t>(8) * kSize + 4) * 4U;
    const std::vector<std::uint8_t> first(pixel, pixel + 4);
    ok = expect(near(first[0], 138) && near(first[1], 90) && near(first[2], 40) &&
                    near(first[3], 128),
                "a translucent fill over a clear target keeps its own colour") &&
         ok;
    // Twenty more calls that never touch the first shape's pixels.
    const path::PathShape right = rect(8.0f, 16.0f, {20, 200, 60, 128});
    for (int call = 0; call < 20; ++call) {
        ok = expect(draw(rasterizer, pixels, std::span(&right, 1)), "a later shape draws") && ok;
    }
    return expect(near(pixel[0], first[0]) && near(pixel[1], first[1]) &&
                      near(pixel[2], first[2]) && pixel[3] == first[3],
                  "later calls leave the pixels they do not cover alone") &&
           ok;
}

} // namespace

int main() {
    const auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (rasterizer == nullptr) {
        tessera::testing::out() << "path_translucent_target: skipped (no ThorVG rasterizer)\n";
        return 0;
    }
    return repeated_calls_keep_colours(*rasterizer) ? 0 : 1;
}
