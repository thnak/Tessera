// SPDX-License-Identifier: MIT
//
// Gradient transform/clip evidence split out of gradient_gpu_tests.cpp so each file stays under
// the source-size limit (iostream batch 7, #1583). The checks share the harness declared in
// gradient_gpu_checks.hpp; this file owns the two transform/clip cases.

#include "gradient_gpu_checks.hpp"

namespace gradient_gpu_checks {

// A rotation about the box centre: the record is quad-local, so the ramp turns with the box. The
// expected colour comes from inverse-mapping the pixel centre; pixels within a pixel and a half of
// the rotated edge are skipped (the quad's own coverage there is the rasteriser's, not the ramp's).
bool follows_a_transform(Harness& harness) {
    constexpr float kAngle = 0.5235988f; // 30 degrees
    const std::array<gradient::Stop, 2> two{{{0.0f, kRed}, {1.0f, kBlue}}};
    gradient::Fill fill;
    fill.rect = {16.0f, 20.0f, 32.0f, 24.0f};
    fill.angle_degrees = 90.0f;
    fill.stops = two;
    const float cx = 32.0f;
    const float cy = 32.0f;
    const float c = std::cos(kAngle);
    const float s = std::sin(kAngle);
    rhi::Mat3 transform = rhi::Mat3::identity();
    // Rotation about (cx, cy): translate, rotate, translate back (row-major 3x3, see rhi::Mat3).
    transform.m[0] = c;
    transform.m[1] = -s;
    transform.m[2] = cx - c * cx + s * cy;
    transform.m[3] = s;
    transform.m[4] = c;
    transform.m[5] = cy - s * cx - c * cy;
    const Frame frame = render(harness, [&](Batched2DRenderer& renderer) {
        renderer.push_transform(transform);
        (void)renderer.push_gradient(fill);
        renderer.pop_transform();
    });
    int worst = 0;
    int checked = 0;
    for (std::uint32_t y = 0; y < kSize; ++y) {
        for (std::uint32_t x = 0; x < kSize; ++x) {
            // Inverse rotation of the pixel centre back into the box's own frame.
            const float px = static_cast<float>(x) + 0.5f - cx;
            const float py = static_cast<float>(y) + 0.5f - cy;
            const float lx = c * px + s * py;
            const float ly = -s * px + c * py;
            const float edge = std::min(fill.rect.width * 0.5f - std::abs(lx),
                                        fill.rect.height * 0.5f - std::abs(ly));
            if (edge < 1.5f) {
                continue;
            }
            // The box's centre is (32, 32), so (lx, ly) is already the quad-local point.
            gradient::Packed packed;
            (void)gradient::pack(fill, packed);
            const rhi::Color color = gradient::evaluate(packed, lx, ly);
            const auto actual = pixel_at(frame.pixels, x, y);
            worst = std::max(
                {worst, std::abs(actual[0] - static_cast<int>(std::lround(color.r * 255.0f))),
                 std::abs(actual[2] - static_cast<int>(std::lround(color.b * 255.0f)))});
            ++checked;
        }
    }
    bool ok = expect(checked > 400, "the rotated box has interior pixels to compare");
    ok = expect(worst <= kTolerance + 1, "a rotated gradient turns with its box") && ok;
    tessera::testing::out() << "gradient_gpu: rotated 30deg worst against the inverse-mapped ramp: "
                            << worst << "/255 over " << checked << " pixels\n";
    return ok;
}

bool rounded_clip_and_flat_opacity(Harness& harness) {
    const std::array<gradient::Stop, 2> two{{{0.0f, kGreen}, {1.0f, kGreen}}};
    gradient::Fill fill;
    fill.rect = kBox;
    fill.stops = two;
    // A rounded clip cuts the corner pixels and keeps the interior.
    const Frame clipped = render(harness, [&](Batched2DRenderer& renderer) {
        renderer.push_clip(tessera::rendering::gpu::clip::uniform_rect(kBox, 16.0f));
        (void)renderer.push_gradient(fill);
        renderer.pop_clip();
    });
    bool ok = expect(pixel_at(clipped.pixels, 32, 32)[1] == 255, "the clipped interior is painted");
    ok = expect(pixel_at(clipped.pixels, 9, 9)[1] == 0, "the rounded corner is cut") && ok;
    ok = expect(pixel_at(clipped.pixels, 8, 32)[1] == 255, "the clip edge keeps the ramp") && ok;

    // A flat layer folds its opacity into every colour, a gradient quad included.
    const Frame faded = render(harness, [&](Batched2DRenderer& renderer) {
        renderer.push_layer(kBox, 0.5f);
        (void)renderer.push_gradient(fill);
        renderer.pop_layer();
    });
    ok = expect(std::abs(pixel_at(faded.pixels, 32, 32)[1] - 128) <= kTolerance,
                "a flat layer at 0.5 halves the ramp") &&
         ok;
    return ok;
}

} // namespace gradient_gpu_checks
