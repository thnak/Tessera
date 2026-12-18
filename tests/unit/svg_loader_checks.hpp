// SPDX-License-Identifier: MIT
//
// Shared harness for the SVG loader checks (svg_loader_tests.cpp plus its split-out case
// files). One primary type per file: the declarations below are the seam; the definitions
// stay in svg_loader_tests.cpp. The fixture directory macro is provided by the CMake target.

#pragma once

#include "path_texture_cache_test_fakes.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/path/path_texture_cache.hpp"
#include "tessera/rendering/path/path_texture_key.hpp"
#include "tessera/rendering/path/svg_loader.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace svg_loader_checks {

namespace path = tessera::rendering::path;

using tessera::test::path_texture::fake_texture;
using tessera::test::path_texture::FakeDevice;
using tessera::test::path_texture::fnv1a;

[[nodiscard]] inline bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "svg_loader: " << message << "\n";
    }
    return condition;
}

constexpr std::uint32_t kIconSize = 64;

// FNV-1a of the rasterized stroke_path.svg at 1x (64x64) and of the PathTextureCache 2x upload.
// Checked in so any process producing different bytes fails; update only alongside a deliberate
// fixture/rasterizer change.
constexpr std::uint64_t kStrokePathFnv1x = 0xaf7e9adbb9f450e3ULL;
constexpr std::uint64_t kStrokePathFnv2x = 0x4363862c336bf9c3ULL;

[[nodiscard]] inline bool near(float lhs, float rhs) {
    return std::fabs(lhs - rhs) <= 1.0e-4f;
}

[[nodiscard]] inline std::vector<std::uint8_t> read_fixture(std::string_view name) {
    const std::string path = std::string(TESSERA_SVG_FIXTURE_DIR) + "/" + std::string(name);
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        tessera::testing::err() << "svg_loader: cannot open fixture " << path << "\n";
        return {};
    }
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(input),
                                     std::istreambuf_iterator<char>());
}

[[nodiscard]] inline std::expected<path::SvgDocument, path::SvgError>
load_fixture(std::string_view name, path::SvgLimits limits = {}) {
    const auto bytes = read_fixture(name);
    if (bytes.empty()) {
        return std::unexpected(path::SvgError::malformed);
    }
    return path::load_svg(std::span<const std::uint8_t>(bytes.data(), bytes.size()), limits);
}

[[nodiscard]] inline bool is_segment(const path::PathSegment& segment, path::SegmentKind kind,
                                     float x, float y) {
    return segment.kind == kind && near(segment.p0.x, x) && near(segment.p0.y, y);
}

[[nodiscard]] inline bool is_rect_outline(const path::Path& path, float left, float top,
                                          float right, float bottom) {
    return path.segments.size() == 5 &&
           is_segment(path.segments[0], path::SegmentKind::move_to, left, top) &&
           is_segment(path.segments[1], path::SegmentKind::line_to, right, top) &&
           is_segment(path.segments[2], path::SegmentKind::line_to, right, bottom) &&
           is_segment(path.segments[3], path::SegmentKind::line_to, left, bottom) &&
           path.segments[4].kind == path::SegmentKind::close;
}

bool reject_unsupported();
bool reject_malformed();
bool pre_scan_depth_budget();
bool gradients(); // svg_loader_gradient_checks.cpp

} // namespace svg_loader_checks
