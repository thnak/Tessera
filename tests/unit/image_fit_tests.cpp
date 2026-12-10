// SPDX-License-Identifier: MIT
//
// CSS `object-fit` placement (issue #1311): where the decoded raster lands in the content box and
// which part of the texture is sampled, for each of contain/cover/fill/none. A pure function, so it
// is checked against the box and source extent directly, no GPU.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/image_fit.hpp"

#include <cmath>

namespace {

using tessera::rendering::rhi::Rect;
using tessera::ui::paint::image_fit_placement;
using tessera::ui::paint::ImageFit;
using tessera::ui::paint::ImagePlacement;
using tessera::ui::paint::parse_object_fit;

int failures = 0;

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.01f;
}

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "image_fit: " << message << "\n";
        ++failures;
    }
    return condition;
}

bool rect_is(const Rect& rect, float x, float y, float w, float h) {
    return near(rect.x, x) && near(rect.y, y) && near(rect.width, w) && near(rect.height, h);
}

} // namespace

int main() {
    const Rect box{10.0f, 20.0f, 100.0f, 50.0f}; // aspect 2.0

    // fill: the whole box, the whole texture.
    {
        const ImagePlacement p = image_fit_placement(box, 400.0f, 400.0f, ImageFit::Fill);
        expect(p.visible && rect_is(p.dest, 10.0f, 20.0f, 100.0f, 50.0f), "fill fills the box");
        expect(rect_is(p.uv, 0.0f, 0.0f, 1.0f, 1.0f), "fill samples the whole texture");
    }

    // contain with a square source in a wide box: fitted to the box height, letterboxed on the
    // sides by (100 - 50)/2 = 25 px.
    {
        const ImagePlacement p = image_fit_placement(box, 400.0f, 400.0f, ImageFit::Contain);
        expect(p.visible && rect_is(p.dest, 35.0f, 20.0f, 50.0f, 50.0f),
               "contain letterboxes a square");
        expect(rect_is(p.uv, 0.0f, 0.0f, 1.0f, 1.0f), "contain samples the whole texture");
    }

    // contain with a tall source (aspect 0.5) in the same 2.0 box: fitted to the box height still,
    // width 25, centred by (100 - 25)/2 = 37.5.
    {
        const ImagePlacement p = image_fit_placement(box, 100.0f, 200.0f, ImageFit::Contain);
        expect(p.visible && rect_is(p.dest, 47.5f, 20.0f, 25.0f, 50.0f),
               "contain fits a tall source inside the box height");
    }

    // cover with a square source in a 2.0 box: the dest fills the box; the source crops vertically
    // (v sub-rect 0.5 tall, centred).
    {
        const ImagePlacement p = image_fit_placement(box, 400.0f, 400.0f, ImageFit::Cover);
        expect(p.visible && rect_is(p.dest, 10.0f, 20.0f, 100.0f, 50.0f), "cover fills the box");
        expect(rect_is(p.uv, 0.0f, 0.25f, 1.0f, 0.5f), "cover crops a square source vertically");
    }

    // cover with a wide source (aspect 4.0) in a 2.0 box: crops horizontally (u 0.5 wide).
    {
        const ImagePlacement p = image_fit_placement(box, 400.0f, 100.0f, ImageFit::Cover);
        expect(p.visible && rect_is(p.uv, 0.25f, 0.0f, 0.5f, 1.0f),
               "cover crops a wide source horizontally");
    }

    // none: intrinsic size, centred, no scaling (natural_scale 1).
    {
        const ImagePlacement p = image_fit_placement(box, 40.0f, 40.0f, ImageFit::None);
        // 40x40 centred in 100x50 at (10,20): x = 10 + (100-40)/2 = 40, y = 20 + (50-40)/2 = 25.
        expect(p.visible && rect_is(p.dest, 40.0f, 25.0f, 40.0f, 40.0f),
               "none draws intrinsic size");
        expect(rect_is(p.uv, 0.0f, 0.0f, 1.0f, 1.0f), "none samples the whole texture");
    }

    // none with a natural_scale of 0.5 (decoded at DPR 2): the intrinsic CSS size is halved to
    // 20x20, centred at (10 + (100-20)/2, 20 + (50-20)/2) = (50, 35).
    {
        const ImagePlacement p = image_fit_placement(box, 40.0f, 40.0f, ImageFit::None, 0.5f);
        expect(p.visible && rect_is(p.dest, 50.0f, 35.0f, 20.0f, 20.0f),
               "none scales the decoded extent by natural_scale");
    }

    // `scale-down` = min(contain, none): a source that already fits is drawn at its intrinsic size
    // (`none`); one larger than the box is contained.
    {
        const ImagePlacement fits =
            image_fit_placement(box, 40.0f, 20.0f, ImageFit::ScaleDown, 1.0f);
        // 40x20 fits the 100x50 box, so intrinsic size, centred: x=10+(100-40)/2=40,
        // y=20+(50-20)/2=35.
        expect(fits.visible && rect_is(fits.dest, 40.0f, 35.0f, 40.0f, 20.0f),
               "scale-down of a fitting source is its intrinsic size");
        const ImagePlacement shrinks =
            image_fit_placement(box, 400.0f, 200.0f, ImageFit::ScaleDown, 1.0f);
        // 400x200 is larger than 100x50, so contain: aspect 2.0 == box aspect, fills the box.
        expect(shrinks.visible && rect_is(shrinks.dest, 10.0f, 20.0f, 100.0f, 50.0f),
               "scale-down of an oversized source is contained");
    }

    // `parse_object_fit` maps the CSS keywords, rejects an unknown one, and accepts `scale-down`.
    {
        expect(parse_object_fit("cover") == ImageFit::Cover, "parse cover");
        expect(parse_object_fit("scale-down") == ImageFit::ScaleDown, "parse scale-down");
        expect(!parse_object_fit("stretch").has_value(), "an unknown object-fit parses to nullopt");
    }

    // A degenerate box or source draws nothing.
    {
        expect(!image_fit_placement(Rect{0, 0, 0, 50}, 40, 40, ImageFit::Cover).visible,
               "a zero-width box is not visible");
        expect(!image_fit_placement(box, 0, 40, ImageFit::Contain).visible,
               "a zero-width source is not visible");
    }

    if (failures == 0) {
        tessera::testing::out() << "image_fit: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
