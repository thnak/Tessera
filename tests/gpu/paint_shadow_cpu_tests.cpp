// SPDX-License-Identifier: MIT
//
// Vulkan-free pixel check of CSS box-shadow through the deterministic CPU sink: the blurred shadow
// fades monotonically away from the box edge and vanishes beyond its reach, a sharp offset shadow
// is exact, the box itself covers the shadow beneath it, and two renders are byte-identical.

#include "tessera/testing/err_stream.hpp"
#include "cpu_paint_sink.hpp"
#include "tessera/rendering/software/cpu_canvas.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <utility>
#include <vector>

namespace {

using tessera::poc::batched2d::CpuPaintSink;
using tessera::rendering::software::CpuCanvas;
using tessera::ui::Node;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

constexpr std::uint32_t kWidth = 160;
constexpr std::uint32_t kHeight = 120;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_shadow_cpu: " << message << "\n";
    }
    return condition;
}

class StubStyles final : public StyleProvider {
public:
    explicit StubStyles(ComputedStyle style)
        : style_(std::move(style)) {}
    ComputedStyle compute(const Node&) override {
        return style_;
    }

private:
    ComputedStyle style_;
};

std::vector<std::uint8_t> render(const char* shadow, const char* background,
                                 const char* radius = nullptr) {
    Node node(1);
    node.set_bounds({40, 30, 80, 60});
    ComputedStyle style;
    style.set("box-shadow", shadow);
    style.set("background-color", background);
    if (radius != nullptr) {
        style.set("border-top-left-radius", radius);
        style.set("border-top-right-radius", radius);
        style.set("border-bottom-right-radius", radius);
        style.set("border-bottom-left-radius", radius);
    }
    StubStyles styles(style);
    CpuCanvas canvas(kWidth, kHeight);
    canvas.clear({1.0f, 1.0f, 1.0f, 1.0f});
    CpuPaintSink sink(canvas);
    paint_scene(node, styles, sink);
    return std::vector<std::uint8_t>(canvas.pixels().begin(), canvas.pixels().end());
}

int red_at(const std::vector<std::uint8_t>& pixels, std::uint32_t x, std::uint32_t y) {
    return pixels[(static_cast<std::size_t>(y) * kWidth + x) * 4];
}

bool blur_fades_with_distance() {
    const auto pixels = render("0 0 16px #000000", "#ff0000");
    bool ok = expect(red_at(pixels, 80, 60) == 255 && red_at(pixels, 41, 31) == 255,
                     "the opaque box covers the shadow beneath it");
    // Walk left from the box edge (x = 39) to the far white (x = 10): never gets darker going out.
    int previous = red_at(pixels, 39, 60);
    bool monotone = true;
    for (int x = 38; x >= 10; --x) {
        const int value = red_at(pixels, static_cast<std::uint32_t>(x), 60);
        monotone = monotone && value >= previous;
        previous = value;
    }
    ok = expect(monotone, "the shadow gets lighter with distance from the box") && ok;
    ok =
        expect(red_at(pixels, 39, 60) < 200, "the shadow is clearly visible at the box edge") && ok;
    ok = expect(red_at(pixels, 39, 60) > 0, "the blurred edge is not solid black") && ok;
    ok = expect(red_at(pixels, 10, 60) == 255 && red_at(pixels, 150, 60) == 255 &&
                    red_at(pixels, 80, 5) == 255,
                "beyond the blur reach the canvas is untouched") &&
         ok;
    return ok;
}

bool sharp_offset_is_exact() {
    const auto pixels = render("10px 10px 0 #000000", "#ff0000");
    return expect(red_at(pixels, 125, 95) == 0, "inside the offset shadow, outside the box") &&
           expect(red_at(pixels, 125, 35) == 255, "right of the box above the shadow is white") &&
           expect(red_at(pixels, 45, 95) == 255, "below the box left of the shadow is white") &&
           expect(red_at(pixels, 60, 60) == 255, "the box is drawn over the shadow") &&
           expect(red_at(pixels, 131, 95) == 255, "the shadow ends at the offset edge");
}

// Issue #461: an outer shadow is clipped inside the border box, so a transparent node shows only
// the page background where its own box covers the shadow - and the shadow outside is untouched.
bool nothing_inside_transparent_box() {
    const auto blurred = render("0 2px 8px rgba(0, 0, 0, 0.3)", "transparent");
    bool ok =
        expect(red_at(blurred, 80, 60) == 255,
               "the centre of a transparent blurred box is the page background") &&
        expect(red_at(blurred, 41, 31) == 255 && red_at(blurred, 118, 88) == 255,
               "the whole border box stays untouched") &&
        expect(red_at(blurred, 80, 95) < 255, "the blurred shadow still paints below the box") &&
        expect(red_at(blurred, 10, 60) == 255 && red_at(blurred, 80, 5) == 255,
               "and nothing beyond its reach");
    const auto sharp = render("8px 8px 0 #000000", "transparent");
    ok = expect(red_at(sharp, 60, 60) == 255 && red_at(sharp, 110, 80) == 255,
                "the overlap of a sharp offset shadow stays the page background") &&
         expect(red_at(sharp, 125, 95) == 0, "the sharp shadow outside the box is unchanged") && ok;
    // A rounded box: the CPU sink approximates rounding by bounds, so the assertion is the stronger
    // one - nothing at all inside the border box, corner triangles included.
    const auto rounded = render("0 2px 8px rgba(0, 0, 0, 0.3)", "transparent", "12px");
    ok = expect(red_at(rounded, 80, 60) == 255 && red_at(rounded, 41, 31) == 255 &&
                    red_at(rounded, 44, 34) == 255,
                "a rounded transparent box shows no shadow inside either") &&
         ok;
    return ok;
}

// Issue #612: an inset shadow is painted inside the border box and never outside it. A sharp inset
// shadow with a spread is the ring between the border box and the inner box; a blurred one fades
// inward from the inner box toward the border box.
bool inset_shadow_paints_inside_only() {
    // A 10 px spread on an 80x60 box leaves a 60x40 inner box: the ring is the 10 px border band.
    const auto sharp = render("inset 0 0 0 10px #000000", "#ff0000");
    bool ok = expect(red_at(sharp, 45, 35) == 0, "the ring is the shadow colour") &&
              expect(red_at(sharp, 80, 60) == 255, "the inner box is the box's own fill") &&
              expect(red_at(sharp, 30, 60) == 255 && red_at(sharp, 130, 60) == 255,
                     "outside the border box is the page background") &&
              expect(red_at(sharp, 80, 20) == 255 && red_at(sharp, 80, 100) == 255,
                     "above and below the border box is the page background");
    // A blurred inset shadow fades inward: the pixel just inside the border box is darker than the
    // pixel near the inner box, and nothing paints outside the border box.
    const auto blurred = render("inset 0 0 16px #000000", "#ff0000");
    ok = expect(red_at(blurred, 41, 60) < red_at(blurred, 60, 60),
                "the blurred inset shadow is darker at the border box than near the inner box") &&
         ok;
    ok = expect(red_at(blurred, 30, 60) == 255 && red_at(blurred, 130, 60) == 255 &&
                    red_at(blurred, 80, 20) == 255 && red_at(blurred, 80, 100) == 255,
                "a blurred inset shadow never paints outside the border box") &&
         ok;
    // The centre of a large box is untouched by a small blur, which is the "recessed well" look.
    ok = expect(red_at(blurred, 80, 60) == 255, "the centre of the box is untouched") && ok;
    return ok;
}

bool deterministic() {
    return expect(render("0 0 12px rgba(0, 0, 0, 0.6)", "#336699") ==
                      render("0 0 12px rgba(0, 0, 0, 0.6)", "#336699"),
                  "two renders are byte-identical") &&
           expect(render("inset 0 0 12px rgba(0, 0, 0, 0.6)", "#336699") ==
                      render("inset 0 0 12px rgba(0, 0, 0, 0.6)", "#336699"),
                  "two inset renders are byte-identical");
}

} // namespace

int main() {
    bool ok = true;
    ok = blur_fades_with_distance() && ok;
    ok = sharp_offset_is_exact() && ok;
    ok = nothing_inside_transparent_box() && ok;
    ok = inset_shadow_paints_inside_only() && ok;
    ok = deterministic() && ok;
    if (!ok) {
        tessera::testing::err() << "paint_shadow_cpu: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "paint_shadow_cpu: ok\n";
    return 0;
}
