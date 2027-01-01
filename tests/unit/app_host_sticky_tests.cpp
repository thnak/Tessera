// SPDX-License-Identifier: MIT
//
// `position: sticky` (docs/specs/scroll-and-gestures-v1.md section 6) through the host's frame:
// stylesheet, layout, the scroll pass, hit testing and damage. Headless and deterministic.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/sticky.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cmath>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using tessera::ui::Node;

constexpr double kStep = 1.0 / 60.0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_host_sticky: " << message << "\n";
    }
    return condition;
}

bool near(float a, float b) {
    return std::abs(a - b) < 0.5f;
}

// Records the fills in paint order.
class NullSink final : public tessera::ui::paint::PaintSink {
public:
    struct Fill {
        tessera::rendering::rhi::Rect rect;
        tessera::rendering::rhi::Color color;
    };
    void fill_rect(const tessera::rendering::rhi::Rect& rect,
                   const tessera::rendering::rhi::Color& color) override {
        fills.push_back({rect, color});
    }
    void fill_rounded_rect(const tessera::rendering::rhi::Rect& rect,
                           const tessera::rendering::rhi::Color& color, float) override {
        fills.push_back({rect, color});
    }
    std::vector<Fill> fills;
};

bool run_frame(tessera::app::AppHost& host) {
    const tessera::app::HostFrame frame = host.begin_frame(kStep);
    NullSink sink;
    (void)host.paint(sink);
    host.end_frame();
    return frame.frame_due;
}

Node& add(Node& parent, tessera::ui::NodeId id, std::string_view kind, std::string_view classes) {
    auto node = std::make_unique<Node>(id);
    node->set_element_kind(kind);
    node->set_class_name(classes);
    return parent.add_child(std::move(node));
}

struct Fixture {
    explicit Fixture(std::string_view css)
        : sheet(tessera::ui::style::compile_stylesheet(css)) {
        root.set_element_kind("View");
        root.set_class_name("root");
        scroller = &add(root, 2, "Scroll", "s");
        scroller->set_scrollable_y(true);
        scroller->set_scrollable_x(true);
    }

    void start() {
        config.width = 320.0f;
        config.height = 240.0f;
        host = std::make_unique<tessera::app::AppHost>(root, std::move(sheet), loop, config);
        for (int i = 0; i < 3; ++i) {
            (void)run_frame(*host);
        }
    }

    Node root{1};
    Node* scroller = nullptr;
    decltype(tessera::ui::style::compile_stylesheet("")) sheet;
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    tessera::app::HostConfig config;
    std::unique_ptr<tessera::app::AppHost> host;
};

constexpr std::string_view kBase = ".root { width: 320px; height: 240px; }"
                                   ".s { width: 100px; height: 200px; }"
                                   ".h { height: 100px; flex-shrink: 0; }"
                                   ".tall { height: 1000px; flex-shrink: 0; }";

bool test_top_and_hit_testing() {
    const std::string css =
        std::string(kBase) + ".k { position: sticky; top: 0; height: 40px; flex-shrink: 0; }";
    Fixture fx(css);
    add(*fx.scroller, 3, "View", "h");
    Node& k = add(*fx.scroller, 4, "View", "k");
    // An opaque later sibling: the sticky box must be hit above it.
    Node& tall = add(*fx.scroller, 5, "View", "tall");
    fx.start();
    Node& scroller = *fx.scroller;

    if (!expect(near(k.bounds().y, 100.0f), "flow position: the top inset is not an offset") ||
        !expect(!run_frame(*fx.host), "idle before scrolling")) {
        return false;
    }
    (void)tessera::ui::scroll_to(scroller, 0.0f, 50.0f);
    if (!expect(near(k.world_bounds().y, 50.0f), "not stuck yet: it scrolls with the content")) {
        return false;
    }
    (void)tessera::ui::scroll_to(scroller, 0.0f, 300.0f);
    if (!expect(near(k.world_bounds().y, 0.0f), "stuck at the top of the viewport") ||
        !expect(near(k.bounds().y, 300.0f), "the box moved in content space") ||
        !expect(scroller.hit_test_deep(10.0f, 10.0f) == &k, "hit at the stuck position") ||
        !expect(scroller.hit_test_deep(10.0f, 60.0f) == &tall, "below it the content is hit")) {
        return false;
    }
    (void)run_frame(*fx.host);
    if (!expect(near(k.world_bounds().y, 0.0f), "a frame keeps it stuck") ||
        !expect(!run_frame(*fx.host), "then the scene is idle again")) {
        return false;
    }
    // A relayout while stuck rewrites the flow position and the shift is reapplied.
    fx.root.set_inline_style_text("height", "230px");
    scroller.set_inline_style_text("height", "180px");
    (void)run_frame(*fx.host);
    (void)run_frame(*fx.host);
    if (!expect(near(k.world_bounds().y, 0.0f), "still stuck after a relayout")) {
        return false;
    }
    (void)tessera::ui::scroll_to(scroller, 0.0f, 0.0f);
    return expect(near(k.bounds().y, 100.0f), "back to the flow position");
}

// The frame after a scroll damages the scroller, and paints the stuck box over a later sibling.
bool test_damage_and_paint_order() {
    const std::string css = std::string(kBase) +
                            ".k { position: sticky; top: 0; height: 40px; flex-shrink: 0;"
                            "     background-color: #ff0000; }"
                            ".tall { background-color: #0000ff; }";
    Fixture fx(css);
    add(*fx.scroller, 3, "View", "h");
    add(*fx.scroller, 4, "View", "k");
    add(*fx.scroller, 5, "View", "tall");
    fx.start();

    (void)tessera::ui::scroll_to(*fx.scroller, 0.0f, 300.0f);
    const tessera::app::HostFrame frame = fx.host->begin_frame(kStep);
    NullSink sink;
    (void)fx.host->paint(sink);
    fx.host->end_frame();
    if (!expect(frame.frame_due && frame.render.damage.rects >= 1, "the scroll damages")) {
        return false;
    }
    int red = -1;
    int blue = -1;
    for (std::size_t i = 0; i < sink.fills.size(); ++i) {
        const NullSink::Fill& fill = sink.fills[i];
        if (fill.color.r > 0.9f && fill.color.b < 0.1f) {
            red = static_cast<int>(i);
            if (!expect(near(fill.rect.y, 0.0f), "painted at the stuck position")) {
                return false;
            }
        } else if (fill.color.b > 0.9f && fill.color.r < 0.1f) {
            blue = static_cast<int>(i);
        }
    }
    return expect(red >= 0 && blue >= 0 && red > blue, "painted over the later sibling");
}

// Every edge, with insets, and a percentage.
bool test_edges() {
    const std::string css = std::string(kBase) +
                            ".w { width: 500px; height: 20px; flex-shrink: 0; }"
                            ".b { position: sticky; bottom: 10px; height: 30px; flex-shrink: 0; }"
                            ".t { position: sticky; top: 10%; height: 30px; flex-shrink: 0; }"
                            ".l { position: sticky; left: 5px; width: 20px; height: 20px; }"
                            ".r { position: sticky; right: 0; width: 20px; height: 20px;"
                            "     margin-left: 400px; }"
                            ".row { display: flex; width: 500px; height: 20px; flex-shrink: 0; }";
    Fixture fx(css);
    Node& t = add(*fx.scroller, 3, "View", "t");
    Node& row = add(*fx.scroller, 4, "View", "row");
    Node& l = add(row, 5, "View", "l");
    Node& r = add(row, 6, "View", "r");
    add(*fx.scroller, 7, "View", "tall");
    Node& b = add(*fx.scroller, 8, "View", "b");
    add(*fx.scroller, 9, "View", "tall");
    fx.start();
    Node& scroller = *fx.scroller;

    const float view = tessera::ui::scrollport_height(scroller);
    const float width = tessera::ui::scrollport_width(scroller);
    if (!expect(near(t.world_bounds().y, view * 0.1f), "a percent top pushes it down at rest") ||
        !expect(near(b.world_bounds().y, view - 40.0f), "bottom keeps a later box in view") ||
        !expect(near(r.world_bounds().x, width - 20.0f), "right keeps it in view")) {
        return false;
    }
    (void)tessera::ui::scroll_to(scroller, 100.0f, 10.0f);
    return expect(near(l.world_bounds().x, 5.0f), "left sticks under horizontal scroll") &&
           expect(near(r.world_bounds().x, width - 20.0f), "right while scrolled sideways") &&
           expect(near(t.world_bounds().y, view * 0.1f), "top while scrolled");
}

// A section header leaves with its section, and the next section's header takes its place.
bool test_containing_block() {
    const std::string css = std::string(kBase) + ".sec { height: 300px; flex-shrink: 0; }"
                                                 ".hd { position: sticky; top: 0; height: 40px; }";
    Fixture fx(css);
    Node& first = add(*fx.scroller, 3, "View", "sec");
    Node& a = add(first, 4, "View", "hd");
    Node& second = add(*fx.scroller, 5, "View", "sec");
    Node& b = add(second, 6, "View", "hd");
    add(*fx.scroller, 7, "View", "tall");
    fx.start();
    Node& scroller = *fx.scroller;

    (void)tessera::ui::scroll_to(scroller, 0.0f, 150.0f);
    if (!expect(near(a.world_bounds().y, 0.0f), "first header stuck")) {
        return false;
    }
    (void)tessera::ui::scroll_to(scroller, 0.0f, 280.0f);
    if (!expect(near(a.world_bounds().y, -20.0f), "pushed out by the end of its section") ||
        !expect(near(b.world_bounds().y, 20.0f), "the next header is still in flow")) {
        return false;
    }
    (void)tessera::ui::scroll_to(scroller, 0.0f, 400.0f);
    return expect(near(b.world_bounds().y, 0.0f), "the second header takes over");
}

// A style change adds and removes stickiness, and a destroyed node leaves the registry.
bool test_style_change_and_removal() {
    const std::string css = std::string(kBase) + ".k { height: 40px; flex-shrink: 0; }"
                                                 ".stick { position: sticky; top: 0; }";
    Fixture fx(css);
    add(*fx.scroller, 3, "View", "h");
    Node& k = add(*fx.scroller, 4, "View", "k");
    add(*fx.scroller, 5, "View", "tall");
    fx.start();
    Node& scroller = *fx.scroller;
    (void)tessera::ui::scroll_to(scroller, 0.0f, 300.0f);
    (void)run_frame(*fx.host);

    k.set_class_name("k stick");
    (void)run_frame(*fx.host);
    if (!expect(near(k.world_bounds().y, 0.0f), "becomes sticky while scrolled")) {
        return false;
    }
    k.set_class_name("k");
    (void)run_frame(*fx.host);
    if (!expect(near(k.bounds().y, 100.0f), "returns to flow") ||
        !expect(tessera::ui::sticky::size() == 0, "unregistered")) {
        return false;
    }
    k.set_class_name("k stick");
    (void)run_frame(*fx.host);
    (void)scroller.remove_child(k); // the returned owner dies here
    return expect(tessera::ui::sticky::size() == 0, "a destroyed node is forgotten");
}

} // namespace

int main() {
    if (!test_top_and_hit_testing()) {
        return 1;
    }
    if (!test_damage_and_paint_order()) {
        return 5;
    }
    if (!test_edges()) {
        return 2;
    }
    if (!test_containing_block()) {
        return 3;
    }
    if (!test_style_change_and_removal()) {
        return 4;
    }
    return 0;
}
