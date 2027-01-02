// SPDX-License-Identifier: MIT
//
// What an AppHost paints while a transform is in motion (Voyage gap V-54): transitions and
// keyframes show intermediate values, settle on the new value, and each frame's redraw plan covers
// both where the box was painted last and where it is painted now.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace tessera;
using ui::Node;
namespace rhi = tessera::rendering::rhi;

// The painted box of the red node, in window coordinates.
struct Sink final : ui::paint::PaintSink {
    std::vector<rhi::Mat3> stack;
    rhi::Rect box{};

    void fill_rect(const rhi::Rect& r, const rhi::Color& c) override {
        if (c.r < 0.9f || c.g > 0.1f) {
            return;
        }
        const rhi::Mat3 m = stack.empty() ? rhi::Mat3::identity() : stack.back();
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        m.transform_point(r.x, r.y, x0, y0);
        m.transform_point(r.right(), r.bottom(), x1, y1);
        box = {x0, y0, x1 - x0, y1 - y0};
    }
    void fill_rounded_rect(const rhi::Rect& r, const rhi::Color& c, float) override {
        fill_rect(r, c);
    }
    bool supports_transform() const override {
        return true;
    }
    void push_transform(const rhi::Mat3& t) override {
        stack.push_back(stack.empty() ? t : stack.back() * t);
    }
    void pop_transform() override {
        stack.pop_back();
    }
};

bool covered(const std::vector<rhi::Scissor>& plan, const rhi::Rect& r) {
    return std::any_of(plan.begin(), plan.end(), [&r](const rhi::Scissor& s) {
        const float left = static_cast<float>(s.x);
        const float top = static_cast<float>(s.y);
        return left <= r.x + 0.5f && top <= r.y + 0.5f &&
               left + static_cast<float>(s.width) >= r.right() - 0.5f &&
               top + static_cast<float>(s.height) >= r.bottom() - 0.5f;
    });
}

struct Run {
    std::vector<rhi::Rect> boxes; // one per frame after the class change
    bool damaged = true;          // every move was inside that frame's redraw plan
};

// A 100x40 red box at (100, 100); `.m` is added, then 30 frames of 1/60 s run.
Run run(const std::string& rules) {
    const std::string css = ".b{position:absolute;top:100px;left:100px;width:100px;height:40px;"
                            "background-color:#ff0000}" +
                            rules;
    Node root{1};
    auto child = std::make_unique<Node>(2);
    child->set_class_name("b");
    Node& box = root.add_child(std::move(child));
    runtime::ManualClock clock;
    runtime::RuntimeLoop loop{clock};
    app::HostConfig config;
    config.width = 600;
    config.height = 600;
    app::AppHost host(root, ui::style::compile_stylesheet(css), loop, config);

    Run out;
    rhi::Rect last{};
    const auto frame = [&](double dt) {
        clock.advance(dt);
        (void)loop.tick();
        const app::HostFrame stepped = host.begin_frame(dt);
        Sink sink;
        (void)host.paint_scene(sink);
        host.end_frame();
        const bool moved = std::abs(sink.box.x - last.x) > 0.5f ||
                           std::abs(sink.box.y - last.y) > 0.5f ||
                           std::abs(sink.box.width - last.width) > 0.5f;
        if (moved && last.width > 0.0f) {
            const auto& plan = stepped.render.redraw_plan.scissors;
            out.damaged = out.damaged && covered(plan, last) && covered(plan, sink.box);
        }
        last = sink.box;
        return sink.box;
    };
    frame(0.0);
    frame(0.0);
    box.set_class_name("b m");
    for (int i = 0; i < 30; ++i) {
        out.boxes.push_back(frame(1.0 / 60));
    }
    return out;
}

// The painted value starts near `from`, passes through the middle, and settles on `to`.
void check(const char* name, const std::string& rules, float rhi::Rect::* field, float from,
           float to) {
    const Run r = run(rules);
    const float low = std::min(from, to);
    const float span = std::abs(to - from);
    int between = 0;
    std::string seen;
    for (const rhi::Rect& box : r.boxes) {
        const float v = box.*field;
        seen += " " + std::to_string(static_cast<int>(std::lround(v)));
        between += v > low + span * 0.1f && v < low + span * 0.9f ? 1 : 0;
    }
    const bool ok = between >= 3 && std::abs(r.boxes.back().*field - to) < 0.5f;
    if (!ok) {
        std::cerr << name << " painted:" << seen << "\n";
    }
    testing::expect(ok, std::string(name) + ": intermediate values, then the new one");
    testing::expect(r.damaged, std::string(name) + ": the redraw plan covers old and new box");
}

std::string transition(const char* from, const char* to) {
    return std::string(".b{") + from + ";transition:all 200ms linear}.b.m{" + to + "}";
}

std::string keyframes(const char* from, const char* to) {
    return std::string("@keyframes k{from{") + from + "}to{" + to +
           "}}.b.m{animation:k 200ms linear both}";
}

// `animation-timeline: view()` measures the subject itself, however tall the boxes around it are:
// a 100 px item half-way into a 600 px scroller is at 50 % of `entry`.
float view_shift_of_nested_item() {
    Node root{1};
    auto scroller = std::make_unique<Node>(2);
    scroller->set_class_name("s");
    Node& list = root.add_child(std::move(scroller));
    auto wrapper = std::make_unique<Node>(3);
    wrapper->set_class_name("w");
    Node& column = list.add_child(std::move(wrapper));
    for (std::uint64_t i = 0; i < 20; ++i) {
        auto item = std::make_unique<Node>(10 + i);
        item->set_class_name("i");
        column.add_child(std::move(item));
    }
    runtime::ManualClock clock;
    runtime::RuntimeLoop loop{clock};
    app::HostConfig config;
    config.width = 400;
    config.height = 600;
    app::AppHost host(
        root,
        ui::style::compile_stylesheet(
            ".s{display:flex;flex-direction:column;overflow:scroll;width:400px;height:600px}"
            ".w{display:flex;flex-direction:column;flex-shrink:0}"
            ".i{width:100px;height:100px;flex-shrink:0;background-color:#ff0000;"
            "animation:a linear both;animation-timeline:view();animation-range:entry}"
            "@keyframes a{from{transform:translateX(100px)}}"),
        loop, config);
    const auto frame = [&] {
        clock.advance(1.0 / 60);
        (void)loop.tick();
        (void)host.begin_frame(1.0 / 60);
        host.end_frame();
    };
    frame();
    frame();
    // Item 9 (content y 900) is then 550 px down the port: half of it is in.
    (void)ui::scroll_to(list, 0.0f, 350.0f);
    frame();
    frame();
    struct Lefts final : ui::paint::PaintSink {
        std::vector<float> shifts;
        void fill_rect(const rhi::Rect&, const rhi::Color&) override {}
        void fill_rounded_rect(const rhi::Rect&, const rhi::Color&, float) override {}
        bool supports_transform() const override {
            return true;
        }
        void push_transform(const rhi::Mat3& t) override {
            shifts.push_back(t.m[2]);
        }
        void pop_transform() override {}
    } sink;
    (void)host.paint_scene(sink);
    // Items above are settled (no transform); the first pushed one is the half-way item.
    return sink.shifts.empty() ? -1.0f : sink.shifts.front();
}

} // namespace

int main() {
    testing::expect(std::abs(view_shift_of_nested_item() - 50.0f) < 0.5f,
                    "view() uses the subject's own height");
    using R = rhi::Rect;
    struct Case {
        const char* name;
        const char* from;
        const char* to;
        float R::* field;
        float start;
        float end;
    };
    const Case cases[] = {
        {"translateX", "transform:translateX(0px)", "transform:translateX(200px)", &R::x, 100, 300},
        {"translateY", "transform:translateY(0px)", "transform:translateY(200px)", &R::y, 100, 300},
        {"translateY %", "transform:translateY(0px)", "transform:translateY(500%)", &R::y, 100,
         300},
        {"translate one to two", "transform:translate(0px)", "transform:translate(0px,200px)",
         &R::y, 100, 300},
        {"none to translateY", "transform:none", "transform:translateY(200px)", &R::y, 100, 300},
        {"added function", "transform:translateX(0px)",
         "transform:translateX(0px) translateY(200px)", &R::y, 100, 300},
        {"scaleY", "transform:scaleY(1)", "transform:scaleY(5)", &R::height, 40, 200},
        {"translate longhand", "translate:0px 0px", "translate:0px 200px", &R::y, 100, 300},
        {"scale longhand", "scale:1", "scale:3", &R::width, 100, 300},
        // The static values of what is not animating still apply (a top-left origin, a longhand).
        {"scale with origin", "transform-origin:0 0;transform:scale(1)",
         "transform-origin:0 0;transform:scale(3)", &R::width, 100, 300},
        {"beside a longhand", "translate:0px 60px;transform:translateX(0px)",
         "translate:0px 60px;transform:translateX(200px)", &R::x, 100, 300},
    };
    for (const Case& c : cases) {
        check((std::string("transition ") + c.name).c_str(), transition(c.from, c.to), c.field,
              c.start, c.end);
        check((std::string("keyframes ") + c.name).c_str(), keyframes(c.from, c.to), c.field,
              c.start, c.end);
    }
    // A keyframe list without its own 0% or 100% starts or ends at the element's value.
    const auto implicit = [](const char* block) {
        return std::string("@keyframes k{") + block + "}.b.m{animation:k 200ms linear both}";
    };
    check("implicit to", implicit("from{transform:translateY(200px)}"), &R::y, 300, 100);
    check("implicit from", implicit("to{transform:translateY(200px)}"), &R::y, 100, 300);
    check("implicit to, longhand", implicit("from{translate:0px 200px}"), &R::y, 300, 100);
    // Both held while it moves: a scaled sheet keeps its corner and its static offset.
    for (const rhi::Rect& box : run(transition("transform-origin:0 0;translate:0px 60px;scale:1",
                                               "transform-origin:0 0;translate:0px 60px;scale:3"))
                                    .boxes) {
        testing::expect(std::abs(box.x - 100) < 0.5f && std::abs(box.y - 160) < 0.5f,
                        "the corner stays put while the sheet scales");
    }
    return testing::g_failures == 0 ? 0 : 1;
}
