// SPDX-License-Identifier: MIT
//
// The overlay scrollbar (docs/specs/interaction-defaults-v1.md section 7.4, issue #1274): thumb
// geometry from the logical content length, the show / hold / fade timeline, the pointer hold, the
// reduced-motion hide, and the thumb the paint pass emits. Deterministic: a fixed dt, no clock.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/scene_style_sync.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scrollbar.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <cmath>
#include <cstddef>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::advance_scrollbar;
using tessera::ui::advance_scrollbars;
using tessera::ui::hold_scrollbar;
using tessera::ui::kScrollbarFade;
using tessera::ui::kScrollbarHold;
using tessera::ui::Node;
using tessera::ui::reveal_scrollbar;
using tessera::ui::scroll_to;
using tessera::ui::scrollbar_geometry;
using tessera::ui::ScrollbarAxis;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::SceneStyleProvider;
using tessera::ui::style::SceneStyleTree;

constexpr double kStep = 1.0 / 60.0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scrollbar: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) < 0.01f;
}

void configure(Node& node, float content_height) {
    node.set_bounds({0, 0, 100, 200});
    node.set_scrollable_y(true);
    node.set_content_size(100.0f, content_height);
}

bool geometry() {
    Node node(1);
    configure(node, 1000.0f); // viewport 200, content 1000, max 800
    auto top = scrollbar_geometry(node, ScrollbarAxis::Vertical);
    if (!expect(top.has_value(), "a scrollable overflowing axis has a scrollbar") ||
        !expect(near(top->thumb.height, 40.0f), "thumb length is viewport^2 / content") ||
        !expect(near(top->thumb.width, 8.0f), "the thumb is 8 px wide") ||
        !expect(near(top->thumb.x, 90.0f), "inset 2 px from the right edge") ||
        !expect(near(top->thumb.y, 0.0f), "at the top at offset 0") ||
        !expect(near(top->track_hit.x, 76.0f) && near(top->track_hit.width, 24.0f) &&
                    near(top->track_hit.height, 200.0f),
                "the hit target is 24 px wide along the whole track")) {
        return false;
    }
    (void)node.set_scroll_offset(0.0f, 400.0f);
    const auto middle = scrollbar_geometry(node, ScrollbarAxis::Vertical);
    (void)node.set_scroll_offset(0.0f, 800.0f);
    const auto bottom = scrollbar_geometry(node, ScrollbarAxis::Vertical);
    if (!expect(near(middle->thumb.y, 80.0f), "half way down at half the offset") ||
        !expect(near(bottom->thumb.y + bottom->thumb.height, 200.0f),
                "the thumb ends at the track end at the maximum offset")) {
        return false;
    }
    // A huge logical length (a long virtual list) still leaves a 24 px thumb.
    node.set_content_size(100.0f, 100000.0f);
    const auto tiny = scrollbar_geometry(node, ScrollbarAxis::Vertical);
    if (!expect(tiny.has_value() && near(tiny->thumb.height, 24.0f), "minimum thumb is 24 px")) {
        return false;
    }
    // Nothing to scroll: content fits, or the axis is not scrollable.
    node.set_content_size(100.0f, 150.0f);
    if (!expect(!scrollbar_geometry(node, ScrollbarAxis::Vertical).has_value(),
                "no scrollbar when the content fits")) {
        return false;
    }
    Node plain(2);
    plain.set_bounds({0, 0, 100, 200});
    plain.set_content_size(100.0f, 1000.0f);
    if (!expect(!scrollbar_geometry(plain, ScrollbarAxis::Vertical).has_value(),
                "no scrollbar on a node that does not scroll")) {
        return false;
    }
    // Horizontal axis: along the bottom edge.
    Node wide(3);
    wide.set_bounds({0, 0, 200, 100});
    wide.set_scrollable_x(true);
    wide.set_content_size(1000.0f, 100.0f);
    const auto h = scrollbar_geometry(wide, ScrollbarAxis::Horizontal);
    return expect(h.has_value() && near(h->thumb.width, 40.0f) && near(h->thumb.y, 90.0f) &&
                      near(h->track_hit.y, 76.0f),
                  "the horizontal thumb runs along the bottom edge");
}

bool timeline() {
    Node node(1);
    configure(node, 1000.0f);
    if (!expect(node.scrollbar_alpha() == 0.0f, "hidden at rest") ||
        !expect(!advance_scrollbar(node, kStep), "a hidden bar is not active")) {
        return false;
    }
    if (!expect(scroll_to(node, 0.0f, 100.0f), "the scroll applies") ||
        !expect(node.scrollbar_alpha() == 1.0f, "a scroll shows the thumb") ||
        !expect(near(node.scrollbar_hold(), kScrollbarHold), "and restarts the hold")) {
        return false;
    }
    std::size_t ticks = 0;
    float previous = 1.0f;
    bool monotonic = true;
    bool fully_shown_through_hold = true;
    while (advance_scrollbar(node, kStep) && ticks < 600) {
        ++ticks;
        monotonic = monotonic && node.scrollbar_alpha() <= previous;
        if (static_cast<double>(ticks) * kStep < static_cast<double>(kScrollbarHold) - kStep) {
            fully_shown_through_hold = fully_shown_through_hold && node.scrollbar_alpha() == 1.0f;
        }
        previous = node.scrollbar_alpha();
    }
    const double total = static_cast<double>(ticks + 1) * kStep;
    if (!expect(fully_shown_through_hold, "fully shown during the 800 ms hold") ||
        !expect(monotonic, "the fade never brightens") ||
        !expect(node.scrollbar_alpha() == 0.0f, "hidden at the end") ||
        !expect(total >= static_cast<double>(kScrollbarHold + kScrollbarFade) - kStep &&
                    total <= static_cast<double>(kScrollbarHold + kScrollbarFade) + 2.0 * kStep,
                "hold 800 ms plus fade 150 ms")) {
        return false;
    }
    // Another scroll brings it back.
    (void)scroll_to(node, 0.0f, 200.0f);
    return expect(node.scrollbar_alpha() == 1.0f, "a later scroll shows it again");
}

bool pointer_hold() {
    Node node(1);
    configure(node, 1000.0f);
    reveal_scrollbar(node);
    hold_scrollbar(node, true);
    for (int i = 0; i < 600; ++i) {
        (void)advance_scrollbar(node, kStep);
    }
    if (!expect(node.scrollbar_alpha() == 1.0f, "a held thumb never fades") ||
        !expect(advance_scrollbar(node, kStep), "and keeps the loop awake")) {
        return false;
    }
    hold_scrollbar(node, false);
    if (!expect(near(node.scrollbar_hold(), kScrollbarHold), "releasing restarts the hold")) {
        return false;
    }
    std::size_t ticks = 0;
    while (advance_scrollbar(node, kStep) && ticks < 600) {
        ++ticks;
    }
    return expect(node.scrollbar_alpha() == 0.0f, "it fades after the release");
}

bool reduced_motion_and_resize() {
    Node node(1);
    configure(node, 1000.0f);
    reveal_scrollbar(node);
    // Reduced motion keeps the hold, then hides with no fade step.
    while (node.scrollbar_hold() > 0.0f && advance_scrollbar(node, kStep, true)) {
    }
    (void)advance_scrollbar(node, kStep, true);
    if (!expect(node.scrollbar_alpha() == 0.0f, "reduced motion hides it without a fade")) {
        return false;
    }
    reveal_scrollbar(node);
    node.set_content_size(100.0f, 150.0f); // now fits
    return expect(!advance_scrollbar(node, kStep), "a bar whose content shrank to fit goes away") &&
           expect(node.scrollbar_alpha() == 0.0f, "and is hidden");
}

bool subtree_walk() {
    Node root(1);
    root.set_bounds({0, 0, 300, 300});
    auto a = std::make_unique<Node>(2);
    configure(*a, 1000.0f);
    Node& first = root.add_child(std::move(a));
    auto b = std::make_unique<Node>(3);
    configure(*b, 1000.0f);
    Node& second = root.add_child(std::move(b));
    reveal_scrollbar(first);
    return expect(advance_scrollbars(root, kStep) == 1, "one active bar of two") &&
           expect(second.scrollbar_alpha() == 0.0f, "the other stays hidden");
}

struct Fill {
    Rect rect;
    Color color;
};

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color& color) override {
        fills.push_back({rect, color});
    }
    void fill_rounded_rect(const Rect& rect, const Color& color, float) override {
        fill_rect(rect, color);
    }
    std::vector<Fill> fills;
};

bool paints_the_thumb() {
    const auto sheet = tessera::ui::style::compile_stylesheet("");
    Node root(1);
    root.set_element_kind("div");
    configure(root, 1000.0f);
    SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    tessera::ui::paint::sync_scene_style(root, styles);

    RecordingSink hidden;
    const auto none = tessera::ui::paint::paint_scene(root, styles, hidden);
    if (!expect(none.scrollbars == 0 && hidden.fills.empty(), "a hidden thumb paints nothing")) {
        return false;
    }

    (void)scroll_to(root, 0.0f, 400.0f);
    tessera::ui::paint::sync_scene_style(root, styles);
    RecordingSink shown;
    const auto stats = tessera::ui::paint::paint_scene(root, styles, shown);
    if (!expect(stats.scrollbars == 1 && shown.fills.size() == 1,
                "a shown thumb paints one quad") ||
        !expect(near(shown.fills[0].rect.x, 90.0f) && near(shown.fills[0].rect.y, 80.0f) &&
                    near(shown.fills[0].rect.width, 8.0f) &&
                    near(shown.fills[0].rect.height, 40.0f),
                "at the thumb rect, not scrolled with the content") ||
        !expect(near(shown.fills[0].color.a, 0.55f), "at full opacity it is 55% grey")) {
        return false;
    }
    // Half way through the fade the quad is translucent.
    {
        while (root.scrollbar_hold() > 0.0f) {
            (void)advance_scrollbar(root, kStep);
        }
        (void)advance_scrollbar(root, kScrollbarFade / 2.0);
        tessera::ui::paint::sync_scene_style(root, styles);
        RecordingSink fading;
        (void)tessera::ui::paint::paint_scene(root, styles, fading);
        return expect(fading.fills.size() == 1 && fading.fills[0].color.a < 0.55f &&
                          fading.fills[0].color.a > 0.0f,
                      "a fading thumb is translucent");
    }
}

} // namespace

int main() {
    int failures = 0;
    const auto check = [&failures](bool condition) {
        if (!condition) {
            ++failures;
        }
    };
    check(geometry());
    check(timeline());
    check(pointer_hold());
    check(reduced_motion_and_resize());
    check(subtree_walk());
    check(paints_the_thumb());
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "scrollbar: ok\n";
    return 0;
}
