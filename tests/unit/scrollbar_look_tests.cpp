// SPDX-License-Identifier: MIT
//
// `scrollbar-width`, `scrollbar-color` and RTL placement of the overlay scrollbar (issue #1405,
// docs/specs/interaction-defaults-v1.md section 7.4): the stylesheet reaches the node through the
// scene style sync, the geometry follows it, and the paint pass uses the chosen colours.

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
#include <memory>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::scrollbar_geometry;
using tessera::ui::ScrollbarAxis;
using tessera::ui::ScrollbarWidth;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::SceneStyleProvider;
using tessera::ui::style::SceneStyleTree;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scrollbar_look: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) < 0.01f;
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

Node& add_scroller(Node& root, std::uint64_t id, const char* classes) {
    auto node = std::make_unique<Node>(id);
    node->set_class_name(classes);
    node->set_element_kind("div");
    node->set_bounds({0, 0, 100, 200});
    node->set_scrollable_y(true);
    node->set_content_size(100.0f, 1000.0f);
    return root.add_child(std::move(node));
}

bool style_reaches_the_node() {
    const auto sheet =
        tessera::ui::style::compile_stylesheet(".thin { scrollbar-width: thin; }\n"
                                               ".none { scrollbar-width: none; }\n"
                                               ".col { scrollbar-color: #ff0000 #00ff00; }\n"
                                               ".rtl { direction: rtl; }\n");
    Node root(1);
    root.set_element_kind("div");
    root.set_bounds({0, 0, 400, 400});
    Node& plain = add_scroller(root, 2, "plain");
    Node& thin = add_scroller(root, 3, "thin");
    Node& none = add_scroller(root, 4, "none");
    Node& col = add_scroller(root, 5, "col");
    Node& rtl = add_scroller(root, 6, "rtl");
    SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    tessera::ui::paint::sync_scene_style(root, styles);

    if (!expect(plain.scrollbar_look().width == ScrollbarWidth::Auto &&
                    !plain.scrollbar_look().has_thumb && !plain.scrollbar_look().rtl,
                "an unstyled scroller keeps the default look") ||
        !expect(thin.scrollbar_look().width == ScrollbarWidth::Thin, "thin reaches the node") ||
        !expect(none.scrollbar_look().width == ScrollbarWidth::None, "none reaches the node") ||
        !expect(col.scrollbar_look().has_thumb && col.scrollbar_look().thumb[0] == 1.0f &&
                    col.scrollbar_look().has_track && col.scrollbar_look().track[1] == 1.0f,
                "scrollbar-color gives the thumb and the track") ||
        !expect(rtl.scrollbar_look().rtl, "direction: rtl reaches the node")) {
        return false;
    }

    const auto thin_geometry = scrollbar_geometry(thin, ScrollbarAxis::Vertical);
    if (!expect(thin_geometry.has_value() && near(thin_geometry->thumb.width, 4.0f) &&
                    near(thin_geometry->track_hit.width, 16.0f),
                "thin is a 4 px thumb in a 16 px hit target")) {
        return false;
    }
    if (!expect(!scrollbar_geometry(none, ScrollbarAxis::Vertical).has_value() &&
                    !tessera::ui::has_scrollbar(none),
                "none leaves no thumb and no hit target")) {
        return false;
    }
    const auto rtl_geometry = scrollbar_geometry(rtl, ScrollbarAxis::Vertical);
    if (!expect(rtl_geometry.has_value() && near(rtl_geometry->thumb.x, 2.0f) &&
                    near(rtl_geometry->track_hit.x, 0.0f),
                "an RTL box puts the vertical thumb on the left, at the inline end")) {
        return false;
    }
    // A steady scene reports nothing new.
    (void)tessera::ui::scroll_to(plain, 0.0f, 0.0f);
    return true;
}

bool paint_uses_the_look() {
    const auto sheet =
        tessera::ui::style::compile_stylesheet(".col { scrollbar-color: #ff0000 #0000ff; }\n");
    Node root(1);
    root.set_element_kind("div");
    root.set_bounds({0, 0, 400, 400});
    Node& col = add_scroller(root, 2, "col");
    SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    tessera::ui::paint::sync_scene_style(root, styles);
    (void)tessera::ui::scroll_to(col, 0.0f, 100.0f);

    RecordingSink sink;
    (void)tessera::ui::paint::paint_scene(root, styles, sink);
    // A track lane first, then the thumb over it.
    if (!expect(sink.fills.size() == 2, "a styled track paints a lane and a thumb")) {
        return false;
    }
    const Fill& lane = sink.fills[0];
    const Fill& thumb = sink.fills[1];
    if (!expect(lane.color.b == 1.0f && near(lane.rect.height, 200.0f), "the lane is the track") ||
        !expect(thumb.color.r == 1.0f && thumb.color.g == 0.0f && near(thumb.color.a, 1.0f),
                "the thumb takes scrollbar-color's first colour")) {
        return false;
    }
    // Pointer over the thumb: the neutral grey denser, a chosen colour already opaque.
    tessera::ui::hold_scrollbar(col, true);
    RecordingSink held;
    (void)tessera::ui::paint::paint_scene(root, styles, held);
    return expect(held.fills.size() == 2 && near(held.fills[1].color.a, 1.0f),
                  "a held coloured thumb stays opaque");
}

// The library's way to theme the thumb: `scrollbar-color` from a theme token, resolved by the
// cascade before the scroll style sync reads it.
bool colour_from_a_theme_token() {
    const auto sheet = tessera::ui::style::compile_stylesheet(
        ":root { --border-strong: #336699; }\n"
        ".tok { scrollbar-color: var(--border-strong) transparent; }\n");
    Node root(1);
    root.set_element_kind("div");
    root.set_bounds({0, 0, 400, 400});
    Node& scroller = add_scroller(root, 2, "tok");
    SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    tessera::ui::paint::sync_scene_style(root, styles);
    const auto look = scroller.scrollbar_look();
    return expect(look.has_thumb && near(look.thumb[0], 0x33 / 255.0f) &&
                      near(look.thumb[2], 0x99 / 255.0f),
                  "a token reaches the thumb colour") &&
           expect(!look.has_track, "a transparent track paints no lane");
}

bool default_denser_when_held() {
    const auto sheet = tessera::ui::style::compile_stylesheet("");
    Node root(1);
    root.set_element_kind("div");
    root.set_bounds({0, 0, 400, 400});
    Node& scroller = add_scroller(root, 2, "");
    SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    tessera::ui::paint::sync_scene_style(root, styles);
    (void)tessera::ui::scroll_to(scroller, 0.0f, 100.0f);
    RecordingSink rest;
    (void)tessera::ui::paint::paint_scene(root, styles, rest);
    tessera::ui::hold_scrollbar(scroller, true);
    RecordingSink held;
    (void)tessera::ui::paint::paint_scene(root, styles, held);
    return expect(rest.fills.size() == 1 && held.fills.size() == 1 &&
                      held.fills[0].color.a > rest.fills[0].color.a,
                  "the neutral thumb is denser while held");
}

} // namespace

int main() {
    int failures = 0;
    const auto check = [&failures](bool condition) {
        if (!condition) {
            ++failures;
        }
    };
    check(style_reaches_the_node());
    check(paint_uses_the_look());
    check(colour_from_a_theme_token());
    check(default_denser_when_held());
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "scrollbar_look: ok\n";
    return 0;
}
