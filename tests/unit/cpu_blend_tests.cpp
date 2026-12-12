// SPDX-License-Identifier: MIT
//
// `mix-blend-mode` on the CPU twin (offscreen-layers.md section 5.2g): the blend table against
// hand-computed Compositing 1 values, and composite_blend_layer over the black/white layer pair
// on exact bytes. The GPU shader mirrors gpu::blend_pixels, so these values also pin the lavapipe
// golden. No GPU.

#include "tessera/rendering/gpu/blend_mode.hpp"
#include "tessera/rendering/software/cpu_blend.hpp"
#include "tessera/rendering/software/cpu_canvas.hpp"
#include "tessera/rendering/software/cpu_layer.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cmath>
#include <cstdint>

namespace {

namespace gpu = tessera::rendering::gpu;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::rendering::software::composite_blend_layer;
using tessera::rendering::software::CpuCanvas;

constexpr Color kBlack{0.0f, 0.0f, 0.0f, 1.0f};
constexpr Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};
constexpr Rect kAll{0.0f, 0.0f, 4.0f, 1.0f};

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "cpu_blend: " << message << "\n";
    }
    return condition;
}

bool near(float a, float b, float tolerance = 0.02f) {
    return std::abs(a - b) <= tolerance;
}

bool triple_near(const gpu::StraightPixel& px, float r, float g, float b) {
    return near(px.r, r) && near(px.g, g) && near(px.b, b);
}

std::array<int, 3> pixel(const CpuCanvas& canvas, std::uint32_t x) {
    const std::size_t index = static_cast<std::size_t>(x) * 4;
    return {canvas.pixels()[index], canvas.pixels()[index + 1], canvas.pixels()[index + 2]};
}

bool near3(const std::array<int, 3>& got, int r, int g, int b, int tolerance = 2) {
    return std::abs(got[0] - r) <= tolerance && std::abs(got[1] - g) <= tolerance &&
           std::abs(got[2] - b) <= tolerance;
}

struct Pair {
    CpuCanvas black{4, 1};
    CpuCanvas white{4, 1};
    Pair() {
        black.clear(kBlack);
        white.clear(kWhite);
    }
    void fill(const Rect& rect, Color color) {
        black.fill_rect(rect, color);
        white.fill_rect(rect, color);
    }
};

CpuCanvas page(Color color) {
    CpuCanvas canvas(4, 1);
    canvas.clear(color);
    return canvas;
}

bool test_blend_table() {
    using gpu::LayerBlendMode;
    const gpu::StraightPixel backdrop{0.2f, 0.4f, 0.6f, 1.0f};
    const gpu::StraightPixel source{0.5f, 0.5f, 0.5f, 1.0f};
    bool ok = true;
    ok = expect(triple_near(gpu::blend_pixels(backdrop, source, LayerBlendMode::Multiply), 0.1f,
                            0.2f, 0.3f),
                "multiply") &&
         ok;
    ok = expect(triple_near(gpu::blend_pixels(backdrop, source, LayerBlendMode::Screen), 0.6f, 0.7f,
                            0.8f),
                "screen") &&
         ok;
    ok = expect(triple_near(gpu::blend_pixels(backdrop, source, LayerBlendMode::Darken), 0.2f, 0.4f,
                            0.5f),
                "darken") &&
         ok;
    ok = expect(triple_near(gpu::blend_pixels(backdrop, source, LayerBlendMode::Lighten), 0.5f,
                            0.5f, 0.6f),
                "lighten") &&
         ok;
    ok = expect(triple_near(gpu::blend_pixels(backdrop, source, LayerBlendMode::Difference), 0.3f,
                            0.1f, 0.1f),
                "difference") &&
         ok;
    ok = expect(triple_near(gpu::blend_pixels(backdrop, source, LayerBlendMode::Exclusion), 0.5f,
                            0.5f, 0.5f),
                "exclusion") &&
         ok;
    ok = expect(triple_near(gpu::blend_pixels(backdrop, source, LayerBlendMode::Plus), 0.7f, 0.9f,
                            1.0f),
                "plus with clamp") &&
         ok;
    // Overlay keys on the backdrop: 0.2 -> 2*0.2*0.5 = 0.2; 0.6 -> 1-2*0.4*0.5 = 0.6.
    ok = expect(triple_near(gpu::blend_pixels(backdrop, source, LayerBlendMode::Overlay), 0.2f,
                            0.4f, 0.6f),
                "overlay at cs=0.5 is the identity") &&
         ok;
    // Hard light at cs=0.25: 2*cb*cs per channel.
    const gpu::StraightPixel quarter{0.25f, 0.25f, 0.25f, 1.0f};
    ok = expect(triple_near(gpu::blend_pixels(backdrop, quarter, LayerBlendMode::HardLight), 0.1f,
                            0.2f, 0.3f),
                "hard-light dark half") &&
         ok;
    // Non-separable: luminosity takes the BACKDROP's hue/saturation at the SOURCE's luminosity:
    // set_lum((0.2,0.4,0.6), 0.5) adds 0.5-0.362 -> (0.338, 0.538, 0.738).
    const float lum = 0.3f * 0.2f + 0.59f * 0.4f + 0.11f * 0.6f;
    ok = expect(triple_near(gpu::blend_pixels(backdrop, source, LayerBlendMode::Luminosity), 0.338f,
                            0.538f, 0.738f),
                "luminosity keeps the backdrop hue") &&
         ok;
    (void)lum;
    ok = expect(
             triple_near(gpu::blend_pixels(backdrop, source, LayerBlendMode::Color), lum, lum, lum),
             "color of grey is its luminosity") &&
         ok;
    // Color takes the source hue/saturation at the backdrop's luminosity; luminosity takes the
    // BACKDROP's hue/saturation at the SOURCE's luminosity. With a saturated source they differ:
    // color keeps the source hue at lum 0.362, luminosity keeps the backdrop hue (0.2, 0.4, 0.6)
    // shifted to lum(source) = 0.38: set_lum adds 0.38-0.362 -> (0.218, 0.418, 0.618).
    const gpu::StraightPixel saturated{0.8f, 0.2f, 0.2f, 1.0f};
    const float lum_sat = 0.3f * 0.8f + 0.59f * 0.2f + 0.11f * 0.2f;
    const gpu::StraightPixel as_color =
        gpu::blend_pixels(backdrop, saturated, LayerBlendMode::Color);
    const gpu::StraightPixel as_lum =
        gpu::blend_pixels(backdrop, saturated, LayerBlendMode::Luminosity);
    ok = expect(std::abs(as_color.r - as_color.g) > 0.1f && std::abs(as_lum.r - 0.218f) < 0.01f &&
                    std::abs(as_lum.g - 0.418f) < 0.01f && std::abs(as_lum.b - 0.618f) < 0.01f &&
                    lum_sat > 0.3f,
                "luminosity keeps the backdrop hue at the source luminosity") &&
         ok;

    // Composite formula (premultiplied): co = (1-as')*Cb*ab + (1-ab)*Cs*as' + B*as'*ab.
    // Over a fully transparent backdrop the source survives UNBLENDED for every mode: multiply
    // against Cb=0 must not erase it.
    const gpu::StraightPixel clear{0.0f, 0.0f, 0.0f, 0.0f};
    const gpu::StraightPixel over_clear =
        gpu::composite_blend(clear, saturated, 1.0f, LayerBlendMode::Multiply);
    ok = expect(std::abs(over_clear.r - 0.8f) < 0.001f && std::abs(over_clear.a - 1.0f) < 0.001f,
                "multiply over a transparent backdrop keeps the source") &&
         ok;
    // Half-transparent backdrop, opaque multiply source: co = 0*C b + 0.5*Cs + 0.5*(Cb*Cs):
    // r = 0.5*0.8 + 0.5*(0.2*0.8) = 0.48; g = 0.5*0.2 + 0.5*(0.4*0.2) = 0.14.
    const gpu::StraightPixel half{0.2f, 0.4f, 0.6f, 0.5f};
    const gpu::StraightPixel over_half =
        gpu::composite_blend(half, saturated, 1.0f, LayerBlendMode::Multiply);
    ok = expect(std::abs(over_half.r - 0.48f) < 0.001f && std::abs(over_half.g - 0.14f) < 0.001f &&
                    std::abs(over_half.a - 1.0f) < 0.001f,
                "multiply over a half backdrop follows the premultiplied formula") &&
         ok;
    // Hue of a saturated source over a grey backdrop keeps the source hue at the backdrop's
    // (zero) saturation: grey at the backdrop luminosity.
    const gpu::StraightPixel grey{0.4f, 0.4f, 0.4f, 1.0f};
    const float grey_lum = 0.4f;
    ok = expect(triple_near(gpu::blend_pixels(grey, source, LayerBlendMode::Hue), grey_lum,
                            grey_lum, grey_lum),
                "hue over grey desaturates to the backdrop") &&
         ok;
    // Color-dodge/burn extremes.
    const gpu::StraightPixel white_source{1.0f, 1.0f, 1.0f, 1.0f};
    const gpu::StraightPixel black_source{0.0f, 0.0f, 0.0f, 1.0f};
    ok = expect(triple_near(gpu::blend_pixels(backdrop, white_source, LayerBlendMode::ColorDodge),
                            1.0f, 1.0f, 1.0f),
                "color-dodge by white saturates") &&
         ok;
    ok = expect(triple_near(gpu::blend_pixels(backdrop, black_source, LayerBlendMode::ColorBurn),
                            0.0f, 0.0f, 0.0f),
                "color-burn by black blackens") &&
         ok;
    return ok;
}

bool test_composite_modes() {
    using gpu::LayerBlendMode;
    bool ok = true;
    {
        Pair layer;
        layer.fill({0.0f, 0.0f, 1.0f, 1.0f}, Color{1.0f, 0.0f, 0.0f, 1.0f});
        CpuCanvas canvas = page(Color{0.0f, 0.0f, 1.0f, 1.0f}); // blue page
        composite_blend_layer(canvas, layer.black, layer.white, kAll, 1.0f,
                              LayerBlendMode::Multiply);
        // Multiply red over blue: (1*0, 0*0, 0*1) = black.
        ok = expect(near3(pixel(canvas, 0), 0, 0, 0), "multiply red over blue is black") && ok;
        ok = expect(pixel(canvas, 1) == std::array<int, 3>{0, 0, 255},
                    "an undrawn pixel keeps the page") &&
             ok;
    }
    {
        Pair layer;
        layer.fill({0.0f, 0.0f, 1.0f, 1.0f}, Color{1.0f, 0.0f, 0.0f, 1.0f});
        CpuCanvas canvas = page(Color{0.0f, 0.0f, 1.0f, 1.0f});
        composite_blend_layer(canvas, layer.black, layer.white, kAll, 1.0f,
                              LayerBlendMode::Difference);
        // |red - blue| per channel = (1, 0, 1) = magenta.
        ok = expect(near3(pixel(canvas, 0), 255, 0, 255), "difference red over blue is magenta") &&
             ok;
    }
    {
        Pair layer;
        layer.fill({0.0f, 0.0f, 1.0f, 1.0f}, Color{0.0f, 1.0f, 0.0f, 1.0f});
        CpuCanvas canvas = page(Color{1.0f, 0.0f, 0.0f, 1.0f}); // red page
        composite_blend_layer(canvas, layer.black, layer.white, kAll, 1.0f, LayerBlendMode::Screen);
        // Screen green over red = (1, 1, 0) = yellow.
        ok = expect(near3(pixel(canvas, 0), 255, 255, 0), "screen green over red is yellow") && ok;
    }
    {
        // Translucent source: half-alpha red multiply over blue at opacity 1.
        // B = (0, 0, 0); out = 0.5 * blue + 0.5 * black = (0, 0, 128).
        Pair layer;
        layer.fill({0.0f, 0.0f, 1.0f, 1.0f}, Color{1.0f, 0.0f, 0.0f, 0.5f});
        CpuCanvas canvas = page(Color{0.0f, 0.0f, 1.0f, 1.0f});
        composite_blend_layer(canvas, layer.black, layer.white, kAll, 1.0f,
                              LayerBlendMode::Multiply);
        ok = expect(near3(pixel(canvas, 0), 0, 0, 128), "half-alpha multiply over blue") && ok;
    }
    {
        // Group opacity folds into the source alpha: opaque red multiply at opacity 0.5 over blue
        // is the same half mix.
        Pair layer;
        layer.fill({0.0f, 0.0f, 1.0f, 1.0f}, Color{1.0f, 0.0f, 0.0f, 1.0f});
        CpuCanvas canvas = page(Color{0.0f, 0.0f, 1.0f, 1.0f});
        composite_blend_layer(canvas, layer.black, layer.white, kAll, 0.5f,
                              LayerBlendMode::Multiply);
        ok = expect(near3(pixel(canvas, 0), 0, 0, 128), "group opacity halves the blend") && ok;
    }
    {
        // Normal is source-over, identical to composite_layer.
        Pair layer;
        layer.fill({0.0f, 0.0f, 1.0f, 1.0f}, Color{1.0f, 0.0f, 0.0f, 0.5f});
        CpuCanvas plain = page(Color{0.0f, 0.0f, 1.0f, 1.0f});
        CpuCanvas blended = page(Color{0.0f, 0.0f, 1.0f, 1.0f});
        tessera::rendering::software::composite_layer(plain, layer.black, layer.white, kAll, 1.0f);
        composite_blend_layer(blended, layer.black, layer.white, kAll, 1.0f,
                              LayerBlendMode::Normal);
        // Identical to source-over up to the pair's 1-LSB recovery rounding (the blend path
        // divides the premultiplied colour back to straight alpha first): measured delta 1.
        const std::array<int, 3> p = pixel(plain, 0);
        ok = expect(near3(pixel(blended, 0), p[0], p[1], p[2], 1),
                    "normal matches source-over within pair rounding") &&
             ok;
    }
    {
        // Overlapping translucent children isolate inside the group before blending: red then
        // green at half alpha each: source-over inside the layer gives premultiplied
        // (0.25, 0.5, 0) at alpha 0.75, straight (1/3, 2/3, 0). Multiply over white keeps the
        // layer colour for the covered 3/4 and the white for the rest:
        // out = 0.25*255 + 0.75*(85, 170, 0) = (128, 192, 64) (the 8-bit pair rounds the thirds).
        // Flat multiply per primitive would darken twice and land far from this.
        Pair layer;
        layer.fill({0.0f, 0.0f, 1.0f, 1.0f}, Color{1.0f, 0.0f, 0.0f, 0.5f});
        layer.fill({0.0f, 0.0f, 1.0f, 1.0f}, Color{0.0f, 1.0f, 0.0f, 0.5f});
        CpuCanvas canvas = page(Color{1.0f, 1.0f, 1.0f, 1.0f});
        composite_blend_layer(canvas, layer.black, layer.white, kAll, 1.0f,
                              LayerBlendMode::Multiply);
        ok = expect(near3(pixel(canvas, 0), 128, 192, 64, 2),
                    "overlapping children blend as one group") &&
             ok;
    }
    return ok;
}

bool test_mismatched_sizes_are_noops() {
    Pair layer;
    layer.fill({0.0f, 0.0f, 1.0f, 1.0f}, Color{1.0f, 0.0f, 0.0f, 1.0f});
    CpuCanvas small(2, 1);
    small.clear(Color{0.0f, 0.0f, 1.0f, 1.0f});
    composite_blend_layer(small, layer.black, layer.white, kAll, 1.0f,
                          gpu::LayerBlendMode::Multiply);
    return expect(pixel(small, 0) == std::array<int, 3>{0, 0, 255},
                  "a size mismatch composites nothing");
}

} // namespace

int main() {
    const bool ok =
        test_blend_table() && test_composite_modes() && test_mismatched_sizes_are_noops();
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "cpu_blend: ok\n";
    return 0;
}
