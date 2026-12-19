// SPDX-License-Identifier: MIT
//
// The string-valued paint properties of the paint-only interpolation sample model
// (ui/frame_interpolation.hpp): `box-shadow` (issue #1731) and the extended whitelist
// `text-shadow` / `clip-path` / `background-image` / `filter` / `backdrop-filter` /
// `mask-image` (issue #1738) blend-or-hold between two ticks. Split out of
// frame_pipeline_style_sync_tests.cpp, which keeps the sync and numeric/transform blending.

#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <cmath>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::Node;
using tessera::ui::frame::capture_paint_sample;
using tessera::ui::frame::interpolate_paint_samples;
using tessera::ui::frame::PaintSamples;
using tessera::ui::style::Declaration;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_pipeline_interpolation: " << message << "\n";
    }
    return condition;
}

PaintSamples sample_paint(Node& node,
                          std::initializer_list<std::pair<const char*, const char*>> values) {
    std::vector<Declaration> declarations;
    declarations.reserve(values.size());
    for (const auto& [property, value] : values) {
        Declaration declaration{property, value, false, 0};
        const auto id = tessera::ui::style::property_id(property);
        if (id != tessera::ui::style::PropertyId::Count) {
            declaration.typed = tessera::ui::style::parse_inline_typed_value(id, value).value_or(
                tessera::ui::style::ComputedValue{});
        }
        declarations.push_back(std::move(declaration));
    }
    PaintSamples samples;
    capture_paint_sample(samples, node, declarations);
    return samples;
}

bool interpolation_blends_box_shadow() {
    Node box(2);
    box.set_bounds({0, 0, 100, 50});
    const PaintSamples previous =
        sample_paint(box, {{"box-shadow", "0px 0px 0px 0px rgb(255, 0, 0)"}});
    const PaintSamples current =
        sample_paint(box, {{"box-shadow", "20px 0px 0px 0px rgb(0, 0, 255)"}});
    bool ok = expect(previous.size() == 1 && current.size() == 1 && previous.at(2).paint &&
                         previous.at(2).paint->box_shadow.has_value() && current.at(2).paint &&
                         current.at(2).paint->box_shadow.has_value(),
                     "both ticks carry a typed box-shadow sample");
    const PaintSamples at_zero = interpolate_paint_samples(previous, current, 0.0);
    const PaintSamples mid = interpolate_paint_samples(previous, current, 0.5);
    const PaintSamples at_one = interpolate_paint_samples(previous, current, 1.0);
    ok = expect(at_zero.at(2).paint && at_zero.at(2).paint->box_shadow &&
                    *at_zero.at(2).paint->box_shadow == *previous.at(2).paint->box_shadow &&
                    at_one.at(2).paint && at_one.at(2).paint->box_shadow &&
                    *at_one.at(2).paint->box_shadow == *current.at(2).paint->box_shadow,
                "alpha 0/1 reproduce the tick shadows") &&
         ok;
    // The blend goes through the shadow interpolator: the offset lerps and the colour mixes, so
    // the midpoint is a 10px shadow between red and blue, not either endpoint.
    ok = expect(mid.at(2).paint && mid.at(2).paint->box_shadow &&
                    mid.at(2).paint->box_shadow->count == 1 &&
                    std::abs(mid.at(2).paint->box_shadow->items[0].offset_x - 10.0f) < 0.01f &&
                    mid.at(2).paint->box_shadow->items[0].color.r > 0.4f &&
                    mid.at(2).paint->box_shadow->items[0].color.b > 0.4f,
                "alpha 0.5 blends the shadow list") &&
         ok;
    // A pair the interpolator cannot blend (mixed `inset`) holds the current tick discrete.
    const PaintSamples inset =
        sample_paint(box, {{"box-shadow", "inset 0px 0px 0px 0px rgb(0, 0, 0)"}});
    const PaintSamples blended_inset = interpolate_paint_samples(inset, current, 0.5);
    ok = expect(blended_inset.at(2).paint && blended_inset.at(2).paint->box_shadow &&
                    *blended_inset.at(2).paint->box_shadow == *current.at(2).paint->box_shadow,
                "an unblendable shadow pair holds the current tick") &&
         ok;
    // A shadow the current tick no longer samples is dropped, not held (the caller's style owns
    // the reverted value).
    PaintSamples dropped = current;
    dropped.erase(2);
    ok = expect(interpolate_paint_samples(previous, dropped, 0.5).empty(),
                "a dropped shadow sample is not held") &&
         ok;
    return ok;
}

// `background-size`/`background-position` blend as length lists and `background-repeat` holds
// the current tick, matching the keyframe sampler (issue #1883 slice 5).
bool interpolation_blends_background_geometry() {
    Node box(2);
    box.set_bounds({0, 0, 100, 50});
    const PaintSamples previous = sample_paint(box, {{"background-size", "100% 66px"},
                                                     {"background-position", "0% 0%"},
                                                     {"background-repeat", "no-repeat"}});
    const PaintSamples current = sample_paint(box, {{"background-size", "100% 100px"},
                                                    {"background-position", "50% 100%"},
                                                    {"background-repeat", "repeat"}});
    bool ok = expect(previous.size() == 1 && current.size() == 1 && previous.at(2).paint &&
                         previous.at(2).paint->background_size.has_value() &&
                         previous.at(2).paint->background_position.has_value() &&
                         previous.at(2).paint->background_repeat.has_value(),
                     "capture keeps all three geometry longhands typed");
    const PaintSamples mid = interpolate_paint_samples(previous, current, 0.5);
    ok = expect(mid.at(2).paint && mid.at(2).paint->background_size.has_value() &&
                    mid.at(2).paint->background_size->count == 1 &&
                    mid.at(2).paint->background_size->values[0].width.kind ==
                        tessera::ui::style::LayerLength::Kind::Percent &&
                    std::abs(mid.at(2).paint->background_size->values[0].height.value - 83.0f) <
                        0.01f,
                "alpha 0.5 blends background-size as a length list") &&
         ok;
    ok = expect(mid.at(2).paint->background_position.has_value() &&
                    mid.at(2).paint->background_position->count == 1 &&
                    std::abs(mid.at(2).paint->background_position->values[0].x.fraction - 0.25f) <
                        0.001f &&
                    std::abs(mid.at(2).paint->background_position->values[0].y.fraction - 0.5f) <
                        0.001f,
                "alpha 0.5 blends background-position as a length list") &&
         ok;
    ok = expect(mid.at(2).paint->background_repeat.has_value() &&
                    *mid.at(2).paint->background_repeat == *current.at(2).paint->background_repeat,
                "background-repeat holds the current tick") &&
         ok;
    ok = expect(
             *interpolate_paint_samples(previous, current, 0.0).at(2).paint->background_size ==
                     *previous.at(2).paint->background_size &&
                 *interpolate_paint_samples(previous, current, 1.0).at(2).paint->background_size ==
                     *current.at(2).paint->background_size,
             "alpha 0/1 reproduce the tick geometry") &&
         ok;
    return ok;
}

bool interpolation_blends_extended_paint_properties() {
    Node box(2);
    box.set_bounds({0, 0, 100, 50});
    bool ok = true;

    // `text-shadow` blends through the shadow interpolator: the offset lerps, the colour mixes.
    const PaintSamples text_previous =
        sample_paint(box, {{"text-shadow", "0px 0px 0px rgb(255, 0, 0)"}});
    const PaintSamples text_current =
        sample_paint(box, {{"text-shadow", "20px 0px 0px rgb(0, 0, 255)"}});
    const PaintSamples text_mid = interpolate_paint_samples(text_previous, text_current, 0.5);
    ok = expect(text_mid.at(2).paint && text_mid.at(2).paint->text_shadow.has_value() &&
                    text_mid.at(2).paint->text_shadow->count == 1 &&
                    std::abs(text_mid.at(2).paint->text_shadow->items[0].offset_x - 10.0f) < 0.01f,
                "alpha 0.5 blends the text-shadow list") &&
         ok;
    ok =
        expect(
            *interpolate_paint_samples(text_previous, text_current, 0.0).at(2).paint->text_shadow ==
                    *text_previous.at(2).paint->text_shadow &&
                *interpolate_paint_samples(text_previous, text_current, 1.0)
                        .at(2)
                        .paint->text_shadow == *text_current.at(2).paint->text_shadow,
            "text-shadow alpha 0/1 reproduce the tick values") &&
        ok;

    // `clip-path` blends through the shape interpolator: the inset edges lerp.
    const PaintSamples clip_previous = sample_paint(box, {{"clip-path", "inset(0px 0px 0px 0px)"}});
    const PaintSamples clip_current =
        sample_paint(box, {{"clip-path", "inset(20px 40px 60px 80px)"}});
    const PaintSamples clip_mid = interpolate_paint_samples(clip_previous, clip_current, 0.5);
    ok = expect(clip_mid.at(2).paint && clip_mid.at(2).paint->clip_path.has_value() &&
                    std::abs(clip_mid.at(2).paint->clip_path->at(0).value - 10.0f) < 0.01f &&
                    std::abs(clip_mid.at(2).paint->clip_path->at(1).value - 20.0f) < 0.01f,
                "alpha 0.5 blends the clip-path insets") &&
         ok;
    // A shape pair the interpolator cannot blend (different functions) holds the current tick.
    const PaintSamples circle = sample_paint(box, {{"clip-path", "circle(10px at 50% 50%)"}});
    const PaintSamples clip_discrete = interpolate_paint_samples(clip_previous, circle, 0.5);
    ok = expect(*clip_discrete.at(2).paint->clip_path == *circle.at(2).paint->clip_path,
                "an unblendable clip-path pair holds the current tick") &&
         ok;

    // `background-image` blends through the gradient interpolator: stop colours mix.
    const PaintSamples grad_previous = sample_paint(
        box, {{"background-image", "linear-gradient(90deg, #ff0000 0%, #ff0000 100%)"}});
    const PaintSamples grad_current = sample_paint(
        box, {{"background-image", "linear-gradient(90deg, #0000ff 0%, #0000ff 100%)"}});
    const PaintSamples grad_mid = interpolate_paint_samples(grad_previous, grad_current, 0.5);
    ok = expect(grad_mid.at(2).paint && grad_mid.at(2).paint->background_image.has_value() &&
                    *grad_mid.at(2).paint->background_image !=
                        *grad_previous.at(2).paint->background_image &&
                    *grad_mid.at(2).paint->background_image !=
                        *grad_current.at(2).paint->background_image,
                "alpha 0.5 blends the background-image gradient") &&
         ok;

    // `filter`, `backdrop-filter` and `mask-image` have no interpolator: the current tick is held
    // (the discrete behaviour the sampler itself uses), never blended and never cleared.
    const PaintSamples filter_previous = sample_paint(box, {{"filter", "blur(0px)"}});
    const PaintSamples filter_current = sample_paint(box, {{"filter", "blur(8px)"}});
    ok = expect(
             interpolate_paint_samples(filter_previous, filter_current, 0.5).at(2).paint->filter ==
                 filter_current.at(2).paint->filter,
             "filter holds the current tick (no interpolator)") &&
         ok;
    const PaintSamples glass_previous = sample_paint(box, {{"backdrop-filter", "blur(0px)"}});
    const PaintSamples glass_current = sample_paint(box, {{"backdrop-filter", "blur(12px)"}});
    ok = expect(interpolate_paint_samples(glass_previous, glass_current, 0.5)
                        .at(2)
                        .paint->backdrop_filter == glass_current.at(2).paint->backdrop_filter,
                "backdrop-filter holds the current tick") &&
         ok;
    const PaintSamples mask_previous =
        sample_paint(box, {{"mask-image", "linear-gradient(90deg, #000 0%, #000 100%)"}});
    const PaintSamples mask_current =
        sample_paint(box, {{"mask-image", "linear-gradient(90deg, #fff 0%, #fff 100%)"}});
    ok = expect(
             interpolate_paint_samples(mask_previous, mask_current, 0.5).at(2).paint->mask_image ==
                 mask_current.at(2).paint->mask_image,
             "mask-image holds the current tick") &&
         ok;

    // A genuinely untyped hole stays on the raw fallback and still blends/discretely holds.
    const PaintSamples hole_previous = sample_paint(box, {{"box-shadow", "1em 0 0 0 #ff0000"}});
    const PaintSamples hole_current = sample_paint(box, {{"box-shadow", "3em 0 0 0 #0000ff"}});
    ok = expect(hole_previous.at(2).raw_paint && hole_current.at(2).raw_paint &&
                    interpolate_paint_samples(hole_previous, hole_current, 0.5)
                        .at(2)
                        .raw_paint->box_shadow.has_value(),
                "an untyped shadow hole keeps the raw fallback") &&
         ok;

    // Every extended field follows the drop-don't-hold rule: absent from the current tick means
    // the caller's style owns the reverted value.
    PaintSamples dropped = text_current;
    dropped.erase(2);
    ok = expect(interpolate_paint_samples(text_previous, dropped, 0.5).empty(),
                "a dropped extended sample is not held") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = interpolation_blends_box_shadow() && ok;
    ok = interpolation_blends_background_geometry() && ok;
    ok = interpolation_blends_extended_paint_properties() && ok;
    if (!ok) {
        tessera::testing::err() << "frame_pipeline_interpolation: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "frame_pipeline_interpolation: ok\n";
    return 0;
}
