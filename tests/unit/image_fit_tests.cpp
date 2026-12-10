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

    // `object-position` (issue #1311): the parse, then the placement of contain, none and cover.
    {
        using tessera::ui::paint::ObjectPosition;
        using tessera::ui::paint::parse_object_position;
        const auto pos = [](const char* text) { return parse_object_position(text); };
        expect(pos("center") && near(pos("center")->x.fraction, 0.5f) &&
                   near(pos("center")->y.fraction, 0.5f),
               "center is 50% 50%");
        expect(pos("left") && near(pos("left")->x.fraction, 0.0f) &&
                   near(pos("left")->y.fraction, 0.5f),
               "a lone horizontal keyword keeps the other axis centred");
        expect(pos("bottom") && near(pos("bottom")->y.fraction, 1.0f) &&
                   near(pos("bottom")->x.fraction, 0.5f),
               "a lone vertical keyword");
        expect(pos("20% 75%") && near(pos("20% 75%")->x.fraction, 0.2f) &&
                   near(pos("20% 75%")->y.fraction, 0.75f),
               "two percentages");
        expect(pos("10px 4px") && near(pos("10px 4px")->x.px, 10.0f) &&
                   near(pos("10px 4px")->y.px, 4.0f) && near(pos("10px 4px")->x.fraction, 0.0f),
               "two px lengths offset from the start edge");
        expect(pos("top left") && near(pos("top left")->x.fraction, 0.0f) &&
                   near(pos("top left")->y.fraction, 0.0f),
               "keywords in either order");
        expect(pos("right 10px bottom 5px") &&
                   near(pos("right 10px bottom 5px")->x.fraction, 1.0f) &&
                   near(pos("right 10px bottom 5px")->x.px, -10.0f) &&
                   near(pos("right 10px bottom 5px")->y.px, -5.0f),
               "edge offsets from the far edges move the content back");
        expect(pos("left 10px top 5px") && near(pos("left 10px top 5px")->x.px, 10.0f) &&
                   near(pos("left 10px top 5px")->y.px, 5.0f),
               "edge offsets from the near edges");
        expect(pos("10px top") && near(pos("10px top")->x.px, 10.0f) &&
                   near(pos("10px top")->y.fraction, 0.0f),
               "a length then a vertical keyword");
        expect(!pos("") && !pos("1em 2em") && !pos("left right") && !pos("top 10px") &&
                   !pos("left left") && !pos("1px 2px 3px 4px 5px") && !pos("10px left"),
               "unmodelled or invalid values parse to nullopt");

        // The box is 100x50 at (10, 20); a 40x20 source is drawn by none and contain.
        const ObjectPosition top_left{{0.0f, 0.0f}, {0.0f, 0.0f}};
        const ObjectPosition bottom_right{{1.0f, 0.0f}, {1.0f, 0.0f}};
        const ObjectPosition offset{{0.0f, 7.0f}, {1.0f, -3.0f}};
        const ImagePlacement none_tl =
            image_fit_placement(box, 40.0f, 20.0f, ImageFit::None, 1.0f, top_left);
        expect(none_tl.visible && rect_is(none_tl.dest, 10.0f, 20.0f, 40.0f, 20.0f),
               "none at the top left");
        const ImagePlacement none_br =
            image_fit_placement(box, 40.0f, 20.0f, ImageFit::None, 1.0f, bottom_right);
        expect(none_br.visible && rect_is(none_br.dest, 70.0f, 50.0f, 40.0f, 20.0f),
               "none at the bottom right");
        const ImagePlacement none_off =
            image_fit_placement(box, 40.0f, 20.0f, ImageFit::None, 1.0f, offset);
        expect(none_off.visible && rect_is(none_off.dest, 17.0f, 47.0f, 40.0f, 20.0f),
               "none: 7px from the left, 3px above the bottom");
        // Contain of a 100x100 source in the 100x50 box is 50x50, with 50 px of free width.
        const ImagePlacement contain_left =
            image_fit_placement(box, 100.0f, 100.0f, ImageFit::Contain, 1.0f, top_left);
        expect(contain_left.visible && rect_is(contain_left.dest, 10.0f, 20.0f, 50.0f, 50.0f),
               "contain at the left edge");
        const ImagePlacement contain_right =
            image_fit_placement(box, 100.0f, 100.0f, ImageFit::Contain, 1.0f, bottom_right);
        expect(contain_right.visible && rect_is(contain_right.dest, 60.0f, 20.0f, 50.0f, 50.0f),
               "contain at the right edge");
        // Cover of a 100x100 source in the 100x50 box crops the height to 50%: 0.5 of the texture.
        const ImagePlacement cover_top =
            image_fit_placement(box, 100.0f, 100.0f, ImageFit::Cover, 1.0f, top_left);
        expect(cover_top.visible && rect_is(cover_top.dest, 10.0f, 20.0f, 100.0f, 50.0f) &&
                   rect_is(cover_top.uv, 0.0f, 0.0f, 1.0f, 0.5f),
               "cover anchored to the top samples the top half");
        const ImagePlacement cover_bottom =
            image_fit_placement(box, 100.0f, 100.0f, ImageFit::Cover, 1.0f, bottom_right);
        expect(rect_is(cover_bottom.uv, 0.0f, 0.5f, 1.0f, 0.5f),
               "cover anchored to the bottom samples the bottom half");
        const ImagePlacement cover_default =
            image_fit_placement(box, 100.0f, 100.0f, ImageFit::Cover);
        expect(rect_is(cover_default.uv, 0.0f, 0.25f, 1.0f, 0.5f), "the default stays centred");
        // 25% of the free (cropped) height: window starts at 0.25 * 0.5 = 0.125 of the texture.
        const ImagePlacement cover_quarter =
            image_fit_placement(box, 100.0f, 100.0f, ImageFit::Cover, 1.0f,
                                ObjectPosition{{0.5f, 0.0f}, {0.25f, 0.0f}});
        expect(rect_is(cover_quarter.uv, 0.0f, 0.125f, 1.0f, 0.5f), "cover at 25% of the crop");
        // A 20 px offset shows content 20 px further down (box 50 of a 100 px content): v0 = 0.2.
        const ImagePlacement cover_px =
            image_fit_placement(box, 100.0f, 100.0f, ImageFit::Cover, 1.0f,
                                ObjectPosition{{0.5f, 0.0f}, {0.0f, -20.0f}});
        expect(rect_is(cover_px.uv, 0.0f, 0.2f, 1.0f, 0.5f),
               "cover with a px offset slides the window");
        const ImagePlacement cover_far =
            image_fit_placement(box, 100.0f, 100.0f, ImageFit::Cover, 1.0f,
                                ObjectPosition{{0.5f, 0.0f}, {0.0f, -900.0f}});
        expect(rect_is(cover_far.uv, 0.0f, 0.5f, 1.0f, 0.5f),
               "the window stays inside the texture: cover never shows a gap");
        const ImagePlacement fill_pos =
            image_fit_placement(box, 10.0f, 10.0f, ImageFit::Fill, 1.0f, bottom_right);
        expect(rect_is(fill_pos.dest, 10.0f, 20.0f, 100.0f, 50.0f), "fill ignores the position");
    }

    if (failures == 0) {
        tessera::testing::out() << "image_fit: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
