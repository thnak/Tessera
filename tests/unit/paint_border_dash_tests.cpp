// SPDX-License-Identifier: MIT

// `border-style: dashed` and `dotted` paint as segments along each edge (issue #1885). The segment
// runs are checked in CSS pixels against Chromium's measured pattern (3 on / 2 off for a 1-2 px
// dashed border, one width on and one width off for dotted), a solid side on the same node stays
// one piece, a rounded uniform border carries the dashes around its corner arcs like Chromium and
// clips their outer edge, and a transformed node maps that clip into device space. A long border
// emits only the dashes that reach the cull rect, each at the position of the unculled pattern.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Mat3;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintContext;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::RoundedClip;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_border_dash: " << message << "\n";
    }
    return condition;
}

bool near(float a, float b) {
    return std::fabs(a - b) < 1e-3f;
}

class StubStyles final : public StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

class RectSink final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color& /*color*/) override {
        rects.push_back(rect);
    }
    void fill_rounded_rect(const Rect& rect, const Color& /*color*/, float /*radius*/) override {
        rects.push_back(rect);
    }
    void fill_rounded_ring(const Rect& /*rect*/, const Color& /*color*/, float /*radius*/,
                           float /*width*/) override {
        ++rings;
    }
    void push_clip(const RoundedClip& clip) override {
        clips.push_back(clip);
    }
    void pop_clip() override {
        ++pops;
    }
    [[nodiscard]] bool supports_transform() const override {
        return true;
    }

    std::vector<Rect> rects;
    std::vector<RoundedClip> clips;
    int pops = 0;
    int rings = 0;
};

ComputedStyle dashed_box(const char* style, const char* width, bool rounded) {
    ComputedStyle computed;
    for (const char* side : {"top", "right", "bottom", "left"}) {
        const std::string prefix = std::string("border-") + side;
        computed.set((prefix + "-width").c_str(), width);
        computed.set((prefix + "-style").c_str(), style);
        computed.set((prefix + "-color").c_str(), "#ff0000");
    }
    if (rounded) {
        for (const char* corner : {"top-left", "top-right", "bottom-right", "bottom-left"}) {
            computed.set((std::string("border-") + corner + "-radius").c_str(), "6px");
        }
    }
    return computed;
}

RectSink paint(const ComputedStyle& style, Mat3 transform = Mat3{}) {
    Node root(1);
    root.set_bounds({0.0f, 0.0f, 40.0f, 20.0f});
    if (transform.m[2] != 0.0f || transform.m[5] != 0.0f) {
        root.set_transform(transform);
    }
    StubStyles styles;
    styles.set(1, style);
    RectSink sink;
    PaintContext context;
    paint_scene(root, styles, sink, context);
    return sink;
}

// The horizontal segments of the top strip (`y == 0`), left to right.
std::vector<Rect> top_segments(const RectSink& sink) {
    std::vector<Rect> segments;
    for (const Rect& rect : sink.rects) {
        if (near(rect.y, 0.0f) && near(rect.height, 1.0f)) {
            segments.push_back(rect);
        }
    }
    std::sort(segments.begin(), segments.end(),
              [](const Rect& lhs, const Rect& rhs) { return lhs.x < rhs.x; });
    return segments;
}

bool dashed_runs() {
    const RectSink sink = paint(dashed_box("dashed", "1px", false));
    const std::vector<Rect> top = top_segments(sink);
    bool ok =
        expect(top.size() == 8, "a 40 px dashed edge is eight 3 px dashes") &&
        expect(near(top[0].x, 0.0f) && near(top[0].width, 3.0f), "the first dash is 3 px long") &&
        expect(near(top[1].x, 5.0f), "the gap before the second dash is 2 px") &&
        expect(near(top[7].x, 35.0f) && near(top[7].width, 3.0f),
               "the last dash fits before the edge ends") &&
        expect(sink.rings == 0, "a dashed border is segments, not a ring");
    // The four sides all paint segments: more than the 8 top pieces.
    ok &= expect(sink.rects.size() > 8, "every side paints segments") && ok;
    return ok;
}

bool dotted_runs() {
    const RectSink sink = paint(dashed_box("dotted", "2px", false));
    std::vector<Rect> top;
    for (const Rect& rect : sink.rects) {
        if (near(rect.y, 0.0f) && near(rect.height, 2.0f)) {
            top.push_back(rect);
        }
    }
    std::sort(top.begin(), top.end(),
              [](const Rect& lhs, const Rect& rhs) { return lhs.x < rhs.x; });
    bool ok = expect(top.size() == 10, "a 40 px dotted edge is ten 2 px dots") &&
              expect(near(top[0].x, 0.0f) && near(top[0].width, 2.0f),
                     "a dot is one border width long") &&
              expect(near(top[1].x, 4.0f), "the dot pitch is two border widths");
    return ok;
}

bool solid_side_stays_one_piece() {
    ComputedStyle style = dashed_box("dashed", "1px", false);
    // Top dashed, the other three solid: the solid sides are single strips, the top is segments.
    for (const char* side : {"right", "bottom", "left"}) {
        style.set((std::string("border-") + side + "-style").c_str(), "solid");
    }
    const RectSink sink = paint(style);
    int solid_left = 0;
    for (const Rect& rect : sink.rects) {
        if (near(rect.x, 0.0f) && near(rect.width, 1.0f) && near(rect.height, 18.0f)) {
            ++solid_left;
        }
    }
    bool ok = expect(solid_left == 1, "a solid side on a dashed node is one strip") &&
              expect(top_segments(sink).size() == 8, "the dashed side still segments");
    return ok;
}

bool rounded_border_clips_segments() {
    const RectSink sink = paint(dashed_box("dashed", "1px", true));
    const auto in_corner = [&](float x0, float y0) {
        return std::any_of(sink.rects.begin(), sink.rects.end(), [&](const Rect& rect) {
            return rect.x >= x0 && rect.x + rect.width <= x0 + 6.0f && rect.y >= y0 &&
                   rect.y + rect.height <= y0 + 6.0f;
        });
    };
    bool ok =
        expect(sink.clips.size() == 1 && sink.pops == 1,
               "a rounded dashed border pushes and pops a corner clip") &&
        expect(!sink.clips.empty() && near(sink.clips.front().top_left, 6.0f),
               "the clip keeps the border radius") &&
        expect(in_corner(0.0f, 0.0f) && in_corner(34.0f, 0.0f) && in_corner(0.0f, 14.0f) &&
                   in_corner(34.0f, 14.0f),
               "each corner arc paints its dashes") &&
        expect(top_segments(sink).size() >= 6, "the straight run between the arcs still segments");
    return ok;
}

bool transformed_border_maps_clip() {
    // The padded frame maps the clip into device space, the gradient regression's rule.
    const RectSink sink = paint(dashed_box("dashed", "1px", true), Mat3::translation(5.0f, 3.0f));
    bool ok = expect(sink.clips.size() == 1, "a transformed rounded border pushes one clip") &&
              expect(!sink.clips.empty() && near(sink.clips.front().rect.x, 5.0f) &&
                         near(sink.clips.front().rect.y, 3.0f),
                     "the clip is mapped to the node's device position") &&
              expect(!sink.clips.empty() && near(sink.clips.front().top_left, 6.0f),
                     "the mapped clip keeps the radius");
    return ok;
}

// A 1 px dashed box 4000 px tall, painted with an optional cull rect and cache.
RectSink paint_tall(bool rounded, const Mat3& transform, const std::optional<Rect>& cull,
                    tessera::ui::paint::PaintCache* cache = nullptr) {
    Node root(1);
    root.set_bounds({0.0f, 0.0f, 40.0f, 4000.0f});
    root.set_transform(transform);
    root.clear_dirty(tessera::ui::Dirty::All);
    StubStyles styles;
    styles.set(1, dashed_box("dashed", "1px", rounded));
    RectSink sink;
    PaintContext context;
    context.cull = cull;
    context.paint_cache = cache;
    paint_scene(root, styles, sink, context);
    return sink;
}

bool same_rects(const std::vector<Rect>& lhs, const std::vector<Rect>& rhs) {
    return std::equal(
        lhs.begin(), lhs.end(), rhs.begin(), rhs.end(), [](const Rect& a, const Rect& b) {
            return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
        });
}

// The pieces of an unculled paint that touch `local` (the cull rect in the node's paint space).
std::vector<Rect> reaching(const std::vector<Rect>& rects, const Rect& local) {
    std::vector<Rect> kept;
    for (const Rect& rect : rects) {
        if (rect.right() > local.x && rect.x < local.right() && rect.bottom() > local.y &&
            rect.y < local.bottom()) {
            kept.push_back(rect);
        }
    }
    return kept;
}

bool culled_dashes_keep_their_phase() {
    bool ok = true;
    for (const bool rounded : {false, true}) {
        const RectSink whole = paint_tall(rounded, Mat3{}, std::nullopt);
        const RectSink culled = paint_tall(rounded, Mat3{}, Rect{0.0f, 1002.0f, 40.0f, 200.0f});
        ok = expect(whole.rects.size() > 1500, "the whole border is one quad per dash") && ok;
        ok = expect(culled.rects.size() <= 2 * 42, "only the visible dashes are emitted") && ok;
        // One pixel of slack on each side of the cull rect.
        ok = expect(same_rects(culled.rects,
                               reaching(whole.rects, Rect{-1.0f, 1001.0f, 42.0f, 202.0f})),
                    "the kept dashes sit exactly where the unculled pattern puts them") &&
             ok;
        const RectSink all = paint_tall(rounded, Mat3{}, Rect{0.0f, 0.0f, 40.0f, 4000.0f});
        ok = expect(same_rects(all.rects, whole.rects), "a covering cull rect drops nothing") && ok;
    }
    // A transformed node paints in its own frame: the world cull rect maps into it.
    const Mat3 moved = Mat3::translation(0.0f, -1000.0f);
    const RectSink whole = paint_tall(false, moved, std::nullopt);
    const RectSink culled = paint_tall(false, moved, Rect{0.0f, 0.0f, 40.0f, 200.0f});
    ok = expect(
             same_rects(culled.rects, reaching(whole.rects, Rect{-1.0f, 999.0f, 42.0f, 202.0f})) &&
                 !culled.rects.empty(),
             "a transformed border is culled in its local frame") &&
         ok;
    return ok;
}

// A trimmed emission holds only one cull rect's dashes, so another rect must not replay it.
bool culled_dashes_are_not_replayed_elsewhere() {
    tessera::ui::paint::PaintCache cache;
    const Rect first{0.0f, 0.0f, 40.0f, 200.0f};
    const Rect second{0.0f, 2000.0f, 40.0f, 200.0f};
    (void)paint_tall(false, Mat3{}, first, &cache);
    const RectSink cached = paint_tall(false, Mat3{}, second, &cache);
    const RectSink live = paint_tall(false, Mat3{}, second);
    bool ok = expect(!live.rects.empty() && same_rects(cached.rects, live.rects),
                     "a new cull rect repaints the dashes it shows");
    // An untrimmed border is still recorded and replayed.
    (void)paint_tall(false, Mat3{}, std::nullopt, &cache);
    const std::uint64_t hits = cache.stats().hits;
    (void)paint_tall(false, Mat3{}, std::nullopt, &cache);
    ok =
        expect(cache.stats().hits == hits + 1, "a whole border still replays from the cache") && ok;
    return ok;
}

} // namespace

int main() {
    bool ok = dashed_runs();
    ok = culled_dashes_keep_their_phase() && ok;
    ok = culled_dashes_are_not_replayed_elsewhere() && ok;
    ok = dotted_runs() && ok;
    ok = solid_side_stays_one_piece() && ok;
    ok = rounded_border_clips_segments() && ok;
    ok = transformed_border_maps_clip() && ok;
    if (!ok) {
        tessera::testing::err() << "paint_border_dash: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "paint_border_dash: ok\n";
    return 0;
}
