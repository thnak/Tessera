// SPDX-License-Identifier: MIT
//
// Responsive image source selection in the paint pass (#1299 decision 4): a node carrying a
// `PaintImageStyle::sources` list selects its candidate by the paint context's `device_scale`, and
// the emitted draw carries the whole list so the sink can fall back (decision 5). The pure
// selection arithmetic is pinned by `image_source_tests`; this pins that the paint pass feeds it
// the right device scale and hands the full chain to the sink.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/image_media.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"

#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::paint::ImageDraw;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

// The exact initializer form `emit_image.cpp` writes for a `srcSet` candidate, compiled here.
// Designated initialization (ADR-051 section 5) keeps the emitted text checked against the
// struct's members: a positional initializer silently broke when #1299 inserted `media` before
// `media_matches`, and no codegen test could see it because it only string-matches. Every member
// is named, as the emitter must too (GCC's `-Wmissing-field-initializers`, on under `-Werror`).
constexpr tessera::ui::paint::ImageSourceCandidate kEmittedDensity{
    .src = "a.png", .x = 2.0f, .w = 0, .media = "", .media_matches = true, .group = 0};
constexpr tessera::ui::paint::ImageSourceCandidate kEmittedWidth{
    .src = "a.png", .x = 0.0f, .w = 800, .media = "", .media_matches = true, .group = 0};
constexpr tessera::ui::paint::ImageSourceCandidate kEmittedPlain{
    .src = "a.png", .x = 0.0f, .w = 0, .media = "", .media_matches = true, .group = 0};
static_assert(kEmittedDensity.x == 2.0f && kEmittedDensity.w == 0);
static_assert(kEmittedWidth.w == 800 && kEmittedWidth.x == 0.0f);
// A plain `srcSet` is one priority group; grouping must not perturb the single-list path.
static_assert(kEmittedPlain.group == 0);
// An authored `srcSet` entry has no `media`, so it must be live under any snapshot.
static_assert(tessera::ui::paint::image_source_matches(kEmittedPlain),
              "an emitted srcSet candidate must match: it carries no media query");

[[nodiscard]] bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_image_sources: " << message << "\n";
    }
    return condition;
}

class StubStyles final : public StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    [[nodiscard]] ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

struct RecordingSink final : PaintSink {
    // The bare image node paints no background, so the fills are no-ops; only images are recorded.
    void fill_rect(const rhi::Rect& /*rect*/, const rhi::Color& /*color*/) override {}
    void fill_rounded_rect(const rhi::Rect& /*rect*/, const rhi::Color& /*color*/,
                           float /*radius*/) override {}
    void fill_rounded_ring(const rhi::Rect& /*rect*/, const rhi::Color& /*color*/, float /*radius*/,
                           float /*width*/) override {}
    void draw_image(const ImageDraw& draw) override {
        draws.push_back(draw);
    }
    std::vector<ImageDraw> draws;
};

bool responsive_selection_by_device_scale() {
    // One node with a 1x and a 2x candidate in a 100 px box. At DPR 1 the pass selects the 1x
    // asset and the 2x one is the fallback; at DPR 2 it selects 2x. Both draws carry the whole
    // list.
    Node node(1);
    node.set_bounds({0.0f, 0.0f, 100.0f, 100.0f});
    PaintData data;
    data.kind = PaintKind::Image;
    tessera::ui::paint::ResponseSources sources;
    sources.candidates[0] = tessera::ui::paint::ImageSourceCandidate{"a@1x.png", 1.0f, 0, "", true};
    sources.candidates[1] = tessera::ui::paint::ImageSourceCandidate{"a@2x.png", 2.0f, 0, "", true};
    sources.count = 2;
    data.image_mut().sources = sources;
    node.set_paint_data(std::move(data));

    StubStyles styles;
    styles.set(1, ComputedStyle{});

    RecordingSink at1;
    tessera::ui::paint::PaintContext context1;
    context1.device_scale = 1.0f;
    paint_scene(node, styles, at1, context1);

    RecordingSink at2;
    tessera::ui::paint::PaintContext context2;
    context2.device_scale = 2.0f;
    paint_scene(node, styles, at2, context2);

    bool ok = expect(at1.draws.size() == 1, "DPR 1: one image draw") &&
              expect(at2.draws.size() == 1, "DPR 2: one image draw");
    if (at1.draws.size() == 1 && at2.draws.size() == 1) {
        ok = expect(at1.draws.front().asset == "a@1x.png", "DPR 1 selects the 1x candidate") && ok;
        ok = expect(at2.draws.front().asset == "a@2x.png", "DPR 2 selects the 2x candidate") && ok;
        ok = expect(at1.draws.front().sources.size() == 2 && at2.draws.front().sources.size() == 2,
                    "the draw carries the whole candidate list as the fallback chain") &&
             ok;
    }
    return ok;
}

bool media_query_selects_by_breakpoint() {
    // A candidate behind `(min-width: 800px)` and an unconditional fallback. With the paint
    // context's media viewport wide the query matches and the wide asset is selected; with it
    // narrow the query does not, and the fallback paints. This is #1299's "resize across a
    // breakpoint re-selects" at the paint pass, not only in the selector.
    Node node(1);
    node.set_bounds({0.0f, 0.0f, 100.0f, 100.0f});
    PaintData data;
    data.kind = PaintKind::Image;
    tessera::ui::paint::ResponseSources sources;
    sources.candidates[0] =
        tessera::ui::paint::ImageSourceCandidate{"wide.png", 1.0f, 0, "(min-width: 800px)", false};
    sources.candidates[1] =
        tessera::ui::paint::ImageSourceCandidate{"narrow.png", 1.0f, 0, "", true};
    sources.count = 2;
    data.image_mut().sources = sources;
    node.set_paint_data(std::move(data));

    StubStyles styles;
    styles.set(1, ComputedStyle{});

    tessera::ui::paint::ImageMediaQueryCache cache;

    RecordingSink wide;
    tessera::ui::paint::PaintContext wide_context;
    wide_context.device_scale = 1.0f;
    wide_context.media.viewport_width = 1200.0;
    wide_context.image_media = &cache;
    paint_scene(node, styles, wide, wide_context);

    RecordingSink narrow;
    tessera::ui::paint::PaintContext narrow_context;
    narrow_context.device_scale = 1.0f;
    narrow_context.media.viewport_width = 600.0;
    narrow_context.image_media = &cache;
    paint_scene(node, styles, narrow, narrow_context);

    bool ok = expect(wide.draws.size() == 1, "wide: one image draw") &&
              expect(narrow.draws.size() == 1, "narrow: one image draw");
    if (wide.draws.size() == 1 && narrow.draws.size() == 1) {
        ok = expect(wide.draws.front().asset == "wide.png",
                    "a wide window selects the media-gated source") &&
             ok;
        ok = expect(narrow.draws.front().asset == "narrow.png",
                    "a narrow window falls back to the unconditional source") &&
             ok;
        ok = expect(wide.draws.front().sources.size() == 2 &&
                        narrow.draws.front().sources.size() == 2,
                    "both draws carry the whole list as the fallback chain") &&
             ok;
    }
    return ok;
}

bool media_change_invalidates_the_record() {
    // The paint cache keys a record by the media fingerprint and the selection. Painting the same
    // tree twice under one context hits the record; changing only the media viewport must miss,
    // because the record's draw holds the previously selected asset.
    Node node(1);
    node.set_bounds({0.0f, 0.0f, 100.0f, 100.0f});
    PaintData data;
    data.kind = PaintKind::Image;
    tessera::ui::paint::ResponseSources sources;
    sources.candidates[0] =
        tessera::ui::paint::ImageSourceCandidate{"wide.png", 1.0f, 0, "(min-width: 800px)", false};
    sources.candidates[1] =
        tessera::ui::paint::ImageSourceCandidate{"narrow.png", 1.0f, 0, "", true};
    sources.count = 2;
    data.image_mut().sources = sources;
    node.set_paint_data(std::move(data));

    StubStyles styles;
    styles.set(1, ComputedStyle{});

    // A cache record only replays for a clean node; a freshly built one is dirty.
    node.clear_dirty(tessera::ui::Dirty::All);

    tessera::ui::paint::PaintCache cache;
    tessera::ui::paint::ImageMediaQueryCache media_cache;

    tessera::ui::paint::PaintContext context;
    context.device_scale = 1.0f;
    context.paint_cache = &cache;
    context.image_media = &media_cache;
    context.media.viewport_width = 1200.0;

    RecordingSink first;
    paint_scene(node, styles, first, context);
    RecordingSink second;
    paint_scene(node, styles, second, context);

    tessera::ui::paint::PaintContext changed = context;
    changed.media.viewport_width = 600.0;
    RecordingSink after;
    paint_scene(node, styles, after, changed);

    const auto stats = cache.stats();
    bool ok = expect(first.draws.size() == 1 && second.draws.size() == 1 && after.draws.size() == 1,
                     "each paint emits one image draw");
    ok = expect(stats.hits >= 1, "the second paint under the same media hit the record") && ok;
    if (after.draws.size() == 1) {
        ok = expect(
                 after.draws.front().asset == "narrow.png",
                 "after the media change the fallback is selected, not the replayed wide source") &&
             ok;
    }
    return ok;
}

bool sizes_sets_the_w_measure() {
    // A 400w/800w list in a 200 px box: without `sizes` the box is the width, so DPR 2 picks the
    // 400w file (density 2). With `sizes="400px"` the 800w file is density 2 and wins. This pins
    // that `sizes` reaches the selector through the whole paint path, not only the helper.
    Node node(1);
    node.set_bounds({0.0f, 0.0f, 200.0f, 200.0f});
    PaintData data;
    data.kind = PaintKind::Image;
    tessera::ui::paint::ResponseSources sources;
    sources.candidates[0] =
        tessera::ui::paint::ImageSourceCandidate{"a-400.png", 0.0f, 400, "", true};
    sources.candidates[1] =
        tessera::ui::paint::ImageSourceCandidate{"b-800.png", 0.0f, 800, "", true};
    sources.count = 2;
    sources.group_sizes[0] = "400px";
    data.image_mut().sources = sources;
    node.set_paint_data(std::move(data));

    StubStyles styles;
    styles.set(1, ComputedStyle{});

    RecordingSink sized;
    tessera::ui::paint::PaintContext context;
    context.device_scale = 2.0f;
    context.media.viewport_width = 1200.0;
    paint_scene(node, styles, sized, context);

    // The same node with no `sizes`: the 200 px box is the measure, so 400w is density 2.
    PaintData unsized_data = *node.paint_data();
    unsized_data.image_mut().sources->group_sizes[0] = "";
    node.set_paint_data(std::move(unsized_data));
    RecordingSink unsized;
    paint_scene(node, styles, unsized, context);

    bool ok = expect(sized.draws.size() == 1 && unsized.draws.size() == 1,
                     "each paint emits one image draw");
    if (sized.draws.size() == 1 && unsized.draws.size() == 1) {
        ok = expect(sized.draws.front().asset == "b-800.png",
                    "sizes=400px at DPR 2 picks the 800w file") &&
             ok;
        ok = expect(unsized.draws.front().asset == "a-400.png",
                    "no sizes at DPR 2 picks the 400w file against the 200 px box") &&
             ok;
    }
    return ok;
}

bool sizes_change_invalidates_the_record() {
    // The selected asset can change when only `sizes` changes, so a record made under one `sizes`
    // must not replay under another: the key folds the resolved layout width. Painting twice with
    // the same `sizes` hits; changing `sizes` misses and re-selects.
    Node node(1);
    node.set_bounds({0.0f, 0.0f, 200.0f, 200.0f});
    PaintData data;
    data.kind = PaintKind::Image;
    tessera::ui::paint::ResponseSources sources;
    sources.candidates[0] =
        tessera::ui::paint::ImageSourceCandidate{"a-400.png", 0.0f, 400, "", true};
    sources.candidates[1] =
        tessera::ui::paint::ImageSourceCandidate{"b-800.png", 0.0f, 800, "", true};
    sources.count = 2;
    sources.group_sizes[0] = "200px";
    data.image_mut().sources = sources;
    node.set_paint_data(std::move(data));
    node.clear_dirty(tessera::ui::Dirty::All);

    StubStyles styles;
    styles.set(1, ComputedStyle{});

    tessera::ui::paint::PaintCache cache;
    tessera::ui::paint::PaintContext context;
    context.device_scale = 2.0f;
    context.paint_cache = &cache;
    context.media.viewport_width = 1200.0;

    RecordingSink first;
    paint_scene(node, styles, first, context);
    RecordingSink second;
    paint_scene(node, styles, second, context);

    // Change only `sizes`; the box, DPR and viewport are unchanged.
    PaintData changed_data = *node.paint_data();
    changed_data.image_mut().sources->group_sizes[0] = "400px";
    node.set_paint_data(std::move(changed_data));
    node.clear_dirty(tessera::ui::Dirty::All);
    RecordingSink after;
    paint_scene(node, styles, after, context);

    const auto stats = cache.stats();
    bool ok = expect(first.draws.size() == 1 && second.draws.size() == 1 && after.draws.size() == 1,
                     "each paint emits one image draw");
    ok = expect(stats.hits >= 1, "the second paint under the same sizes hit the record") && ok;
    if (first.draws.size() == 1 && after.draws.size() == 1) {
        ok = expect(first.draws.front().asset == "a-400.png",
                    "sizes=200px at DPR 2 picks the 400w file") &&
             ok;
        ok = expect(after.draws.front().asset == "b-800.png",
                    "after sizes becomes 400px the 800w file paints, not the replayed one") &&
             ok;
    }
    return ok;
}

bool picture_groups_select_first_match() {
    // A `<picture>`: a matching `<source>` (group 0) with a 3x file, and the `<img>` fallback
    // (group 1) with a 1x file. The matching source wins at any DPR -- a flat density race would
    // have taken the fallback at DPR 1. This pins that the paint path builds the per-group widths
    // and passes them to the grouped selector.
    Node node(1);
    node.set_bounds({0.0f, 0.0f, 200.0f, 200.0f});
    PaintData data;
    data.kind = PaintKind::Image;
    tessera::ui::paint::ResponseSources sources;
    sources.candidates[0] =
        tessera::ui::paint::ImageSourceCandidate{"wide-3x.png", 3.0f, 0, "", true, 0};
    sources.candidates[1] =
        tessera::ui::paint::ImageSourceCandidate{"fallback-1x.png", 1.0f, 0, "", true, 1};
    sources.count = 2;
    data.image_mut().sources = sources;
    node.set_paint_data(std::move(data));

    StubStyles styles;
    styles.set(1, ComputedStyle{});
    tessera::ui::paint::PaintContext context;
    context.device_scale = 1.0f;
    context.media.viewport_width = 1200.0;
    RecordingSink sink;
    paint_scene(node, styles, sink, context);
    bool ok = expect(sink.draws.size() == 1, "the picture emits one image draw");
    if (sink.draws.size() == 1) {
        ok = expect(sink.draws.front().asset == "wide-3x.png",
                    "the matching source group wins over the denser-matching fallback") &&
             ok;
        ok = expect(sink.draws.front().sources.size() == 2,
                    "the draw still carries the whole fallback chain") &&
             ok;
    }
    return ok;
}

bool picture_group_sizes_are_per_group() {
    // Group 0 declares `sizes="200px"` and holds 400w (density 2); group 1 declares
    // `sizes="400px"` and holds 400w (density 1). At DPR 2, group 0's 400w covers (2 >= 2) and the
    // group matches, so it wins -- proving the width came from the group's own `sizes`, not the
    // list's would-be single one.
    Node node(1);
    node.set_bounds({0.0f, 0.0f, 400.0f, 200.0f});
    PaintData data;
    data.kind = PaintKind::Image;
    tessera::ui::paint::ResponseSources sources;
    sources.candidates[0] =
        tessera::ui::paint::ImageSourceCandidate{"src-400.png", 0.0f, 400, "", true, 0};
    sources.candidates[1] =
        tessera::ui::paint::ImageSourceCandidate{"img-400.png", 0.0f, 400, "", true, 1};
    sources.count = 2;
    sources.group_sizes[0] = "200px";
    sources.group_sizes[1] = "400px";
    data.image_mut().sources = sources;
    node.set_paint_data(std::move(data));

    StubStyles styles;
    styles.set(1, ComputedStyle{});
    tessera::ui::paint::PaintContext context;
    context.device_scale = 2.0f;
    context.media.viewport_width = 1200.0;
    RecordingSink sink;
    paint_scene(node, styles, sink, context);
    bool ok = expect(sink.draws.size() == 1, "the sized picture emits one image draw");
    if (sink.draws.size() == 1) {
        ok = expect(sink.draws.front().asset == "src-400.png",
                    "group 0's sizes=200px makes its 400w cover DPR 2, so it wins") &&
             ok;
    }
    return ok;
}

// Issue #1311: the CSS `object-fit` property on the node wins over the `Image fit=` prop's value in
// the draw; an un-declared property keeps the prop's fit.
bool object_fit_property_sets_the_draw() {
    Node node(1);
    node.set_bounds({0.0f, 0.0f, 100.0f, 100.0f});
    PaintData data;
    data.kind = PaintKind::Image;
    data.image_mut().asset = "a.png";
    data.image_mut().fit = tessera::ui::paint::ImageFit::Contain; // the prop's value
    node.set_paint_data(std::move(data));

    // The property says cover; the draw follows the property.
    StubStyles styles;
    ComputedStyle computed;
    computed.set("object-fit", "cover");
    styles.set(1, computed);
    RecordingSink with_property;
    paint_scene(node, styles, with_property, tessera::ui::paint::PaintContext{});

    // No declaration: the prop's contain is kept. The style is the registry's *initial* style --
    // a real computed style, so `find` returns the default `fill` for the un-declared
    // `object-fit`; that default must NOT override the prop (the bug: `find` alone cannot tell a
    // declaration from the initial value).
    StubStyles plain;
    plain.set(1, tessera::ui::style::PropertyRegistry{}.initial_style());
    RecordingSink without;
    paint_scene(node, plain, without, tessera::ui::paint::PaintContext{});

    return expect(with_property.draws.size() == 1 && without.draws.size() == 1,
                  "one image draw each") &&
           expect(with_property.draws.front().fit == tessera::ui::paint::ImageFit::Cover,
                  "object-fit: cover styles the draw") &&
           expect(without.draws.front().fit == tessera::ui::paint::ImageFit::Contain,
                  "an initial (undeclared) object-fit keeps the Image fit prop");
}
} // namespace

int main() {
    if (!responsive_selection_by_device_scale()) {
        tessera::testing::err() << "paint_image_sources: FAILED\n";
        return 1;
    }
    if (!media_query_selects_by_breakpoint()) {
        tessera::testing::err() << "paint_image_sources: FAILED (media)\n";
        return 1;
    }
    if (!media_change_invalidates_the_record()) {
        tessera::testing::err() << "paint_image_sources: FAILED (cache)\n";
        return 1;
    }
    if (!sizes_sets_the_w_measure()) {
        tessera::testing::err() << "paint_image_sources: FAILED (sizes)\n";
        return 1;
    }
    if (!sizes_change_invalidates_the_record()) {
        tessera::testing::err() << "paint_image_sources: FAILED (sizes cache)\n";
        return 1;
    }
    if (!picture_groups_select_first_match()) {
        tessera::testing::err() << "paint_image_sources: FAILED (picture groups)\n";
        return 1;
    }
    if (!picture_group_sizes_are_per_group()) {
        tessera::testing::err() << "paint_image_sources: FAILED (picture sizes)\n";
        return 1;
    }
    if (!object_fit_property_sets_the_draw()) {
        tessera::testing::err() << "paint_image_sources: FAILED (object-fit)\n";
        return 1;
    }
    tessera::testing::out() << "paint_image_sources: ok\n";
    return 0;
}
