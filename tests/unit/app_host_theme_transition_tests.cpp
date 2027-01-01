// SPDX-License-Identifier: MIT

// A theme switch is an ordinary style change for CSS transitions (stylesheet-v1.md section 9.2,
// gap V-07): a declared transition on color, background-color or border-color runs from the old
// theme's computed value to the new one, and reduced motion applies it at once. Painted through a
// deterministic CPU sink; no GPU, font or wall clock.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <cmath>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::TextDraw;
using tessera::ui::style::compile_stylesheet;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "app_host_theme_transition: " << message << "\n";
        ++failures;
    }
}

int byte(float value) {
    return static_cast<int>(std::lround(value * 255.0f));
}

// The last color painted for the box fill, the border ring and each text run.
class Colors final : public PaintSink {
public:
    // A thin rectangle is a border edge; the large one is the background.
    void fill_rect(const Rect& rect, const Color& color) override {
        (rect.width <= 2.0f || rect.height <= 2.0f ? ring : fill) = byte(color.r);
    }
    void fill_rounded_rect(const Rect& rect, const Color& color, float) override {
        fill_rect(rect, color);
    }
    void draw_text(const TextDraw& run) override {
        if (run.text == "own") {
            own_text = byte(run.color.r);
        } else if (run.text == "nested") {
            nested_text = byte(run.color.r);
        } else if (run.text == "inherited") {
            inherited_text = byte(run.color.r);
        }
    }

    int fill = -1;
    int ring = -1;
    int own_text = -1;
    int inherited_text = -1;
    int nested_text = -1;
};

constexpr std::string_view kThemes = R"({"schemaVersion": 1, "start": "light", "themes": {
    "light": { "--bg": "#ffffff", "--fg": "#000000", "--line": "#c8c8c8" },
    "dark":  { "--bg": "#000000", "--fg": "#ffffff", "--line": "#282828" }}})";

struct Fixture {
    Node root{1};
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    std::unique_ptr<tessera::app::AppHost> host;

    explicit Fixture(std::string_view css) {
        Node& box = child(root, 2, "box");
        Node& text = child(box, 3, "inherited");
        set_text(text, "inherited");
        set_text(child(box, 4, "own"), "own");
        set_text(child(child(box, 5, "wrap"), 6, "nested"), "nested");
        tessera::app::HostConfig config;
        config.width = 320;
        config.height = 200;
        host = std::make_unique<tessera::app::AppHost>(root, compile_stylesheet(css), loop, config);
        host->register_embedded_theme(tessera::ui::style::serialize_theme_asset(
            *tessera::ui::style::parse_theme_asset(kThemes)));
    }

    static Node& child(Node& parent, tessera::ui::NodeId id, std::string_view name) {
        auto node = std::make_unique<Node>(id);
        node->set_class_name(name);
        return parent.add_child(std::move(node));
    }

    static void set_text(Node& node, std::string text) {
        PaintData data;
        data.kind = tessera::ui::PaintKind::Text;
        data.text = std::move(text);
        node.set_paint_data(std::move(data));
    }

    // The box itself, which a test reclasses the way a state change would.
    Node& box() {
        return *root.children().front();
    }

    // One frame of `dt` seconds, fully repainted so every color is reported.
    Colors frame(double dt) {
        (void)host->begin_frame(dt);
        Colors colors;
        (void)host->paint(colors, true);
        host->end_frame();
        return colors;
    }

    // Frames of 10 ms up to `seconds`; returns the last one.
    Colors run(double seconds) {
        Colors colors;
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 100.0)); ++i) {
            colors = frame(0.01);
        }
        return colors;
    }
};

constexpr std::string_view kCss = R"(
* { transition: background-color 400ms linear, color 400ms linear, border-color 400ms linear; }
.box { width: 200px; height: 100px; background-color: var(--bg); color: var(--fg);
       border: 2px solid var(--line); }
.own { color: var(--fg); }
)";

bool between(int value, int low, int high) {
    return value > low && value < high;
}

void declared_transitions_run_on_a_theme_switch() {
    Fixture fixture(kCss);
    const Colors light = fixture.run(0.05);
    check(light.fill == 255 && light.ring == 200 && light.own_text == 0 &&
              light.inherited_text == 0,
          "the light theme paints without transitioning from the defaults");

    check(fixture.host->set_theme("dark"), "the switch is accepted");
    const Colors start = fixture.frame(0.0);
    check(start.fill == 255, "background-color starts at the old theme's value");
    check(start.ring == 200, "border-color starts at the old theme's value");
    check(start.own_text == 0, "color starts at the old theme's value");

    const Colors mid = fixture.run(0.2);
    check(between(mid.fill, 60, 200), "background-color is between the themes halfway");
    check(between(mid.ring, 60, 180), "border-color is between the themes halfway");
    check(between(mid.own_text, 60, 200), "color is between the themes halfway");
    check(between(mid.inherited_text, 60, 200),
          "inherited text color fades under the universal rule");

    const Colors end = fixture.run(0.4);
    check(end.fill == 0 && end.ring == 40 && end.own_text == 255 && end.inherited_text == 255,
          "every color ends at the new theme's value");
    (void)fixture.run(0.05);
    check(!fixture.host->begin_frame(0.01).frame_due, "a finished switch idles");
    fixture.host->end_frame();
}

// Only the box declares anything: each listed property must reach the screen, not just the last.
void several_transitions_on_one_node_all_run() {
    for (const std::string_view list :
         {"background-color 400ms linear, color 400ms linear",
          "color 400ms linear, border-color 400ms linear, background-color 400ms linear",
          "all 400ms linear"}) {
        Fixture fixture(".box { width: 200px; height: 100px; background-color: var(--bg); "
                        "color: var(--fg); border: 2px solid var(--line); transition: " +
                        std::string(list) + "; }");
        (void)fixture.run(0.05);
        (void)fixture.host->set_theme("dark");
        check(fixture.frame(0.0).fill == 255, "the background starts at the old value");
        check(between(fixture.run(0.2).fill, 60, 200), "the background is still fading halfway");
    }
}

// `background`, `border` and `border-color` as written by an app, in the declaration and in the
// transition list.
void shorthand_declarations_and_names() {
    for (const std::string_view list : {"background 400ms linear, border 400ms linear",
                                        "background 400ms linear, border-color 400ms linear"}) {
        Fixture fixture(".box { width: 200px; height: 100px; background: var(--bg); "
                        "border: 2px solid var(--line); transition: " +
                        std::string(list) + "; }");
        (void)fixture.run(0.05);
        (void)fixture.host->set_theme("dark");
        (void)fixture.frame(0.0);
        const Colors mid = fixture.run(0.2);
        check(between(mid.fill, 60, 200), "a background shorthand fades");
        check(between(mid.ring, 60, 180), "a border shorthand's colour fades");
    }
}

void a_second_switch_retargets_from_what_is_shown() {
    Fixture fixture(kCss);
    (void)fixture.run(0.05);
    (void)fixture.host->set_theme("dark");
    const Colors mid = fixture.run(0.2);
    (void)fixture.host->set_theme("light");
    const Colors back = fixture.frame(0.0);
    check(std::abs(back.fill - mid.fill) < 20, "the way back starts from the shown color");
    check(fixture.run(0.5).fill == 255, "and ends at the first theme");
}

void reduced_motion_switches_at_once() {
    Fixture fixture(kCss);
    (void)fixture.run(0.05);
    fixture.host->set_reduced_motion(true);
    (void)fixture.run(0.05);
    (void)fixture.host->set_theme("dark");
    const Colors first = fixture.frame(0.01);
    check(first.fill == 0 && first.ring == 40 && first.own_text == 255 &&
              first.inherited_text == 255,
          "reduced motion shows the new theme in the first frame");
}

void no_transition_switches_at_once() {
    Fixture fixture(".box { width: 200px; height: 100px; background-color: var(--bg); }");
    (void)fixture.run(0.05);
    (void)fixture.host->set_theme("dark");
    check(fixture.frame(0.0).fill == 0, "without a transition the switch is instant");
}

// Only the box declares the transition; its descendants only inherit `color`, as in a browser.
constexpr std::string_view kInherit = R"(
.box { width: 200px; height: 60px; color: var(--fg); transition: color 400ms linear; }
.own { color: var(--line); }
)";

void inherited_color_follows_the_ancestor() {
    Fixture fixture(kInherit);
    std::size_t events = 0;
    std::size_t elsewhere = 0;
    fixture.host->animations().add_event_listener(
        [&](const tessera::ui::animation::AnimationEvent& event) {
            ++(event.target == 2 ? events : elsewhere);
        });
    const Colors light = fixture.run(0.05);
    check(light.inherited_text == 0 && light.nested_text == 0 && light.own_text == 200,
          "the first style starts nothing");

    (void)fixture.host->set_theme("dark");
    const Colors start = fixture.frame(0.0);
    check(start.inherited_text == 0 && start.nested_text == 0,
          "inherited color starts at the old value, at any depth");
    check(start.own_text == 40, "a descendant with its own color switches at once");

    (void)fixture.run(0.19);
    const tessera::app::HostFrame step = fixture.host->begin_frame(0.01);
    check(step.frame_due && !step.style_rebuilt, "a fading frame restyles nothing");
    check(!step.render.full_redraw, "a fading frame repaints only part of the window");
    for (const auto& scissor : step.render.redraw_plan.scissors) {
        check(scissor.x + static_cast<int>(scissor.width) <= 204 &&
                  scissor.y + static_cast<int>(scissor.height) <= 64,
              "damage stays on the transitioning box");
    }
    Colors mid;
    (void)fixture.host->paint(mid, true);
    fixture.host->end_frame();
    check(between(mid.inherited_text, 60, 200) && mid.inherited_text == mid.nested_text,
          "inherited color is the animated value");

    const Colors end = fixture.run(0.4);
    check(end.inherited_text == 255 && end.nested_text == 255, "and ends at the new value");
    (void)fixture.run(0.05);
    check(events > 0 && elsewhere == 0, "only the declaring node reports transition events");
    check(!fixture.host->begin_frame(0.01).frame_due, "a finished fade idles");
    fixture.host->end_frame();
}

void inherited_color_retargets_mid_flight() {
    Fixture fixture(kInherit);
    (void)fixture.run(0.05);
    (void)fixture.host->set_theme("dark");
    const Colors mid = fixture.run(0.2);
    (void)fixture.host->set_theme("light");
    const Colors back = fixture.frame(0.0);
    check(std::abs(back.nested_text - mid.nested_text) < 20,
          "the way back starts from the shown color");
    check(fixture.run(0.5).nested_text == 0, "and ends at the first theme");
}

// A hover or a class change fades the descendants as a theme switch does, and once the
// declaration is gone a later change shows at once.
void inherited_color_follows_a_class_change() {
    Fixture fixture(".box { width: 100px; height: 60px; color: #000000; }"
                    ".fade { transition: color 400ms linear; }"
                    ".on { color: #ffffff; }");
    fixture.box().set_class_name("box fade");
    (void)fixture.run(0.05);
    fixture.box().set_class_name("box fade on");
    (void)fixture.frame(0.0);
    check(between(fixture.run(0.2).nested_text, 60, 200), "a class change fades inherited color");
    check(fixture.run(0.4).nested_text == 255, "and ends at the new value");

    fixture.box().set_class_name("box on");
    (void)fixture.run(0.05);
    fixture.box().set_class_name("box");
    check(fixture.frame(0.0).nested_text == 0,
          "without a transition no faded value lingers on a descendant");
}

void inherited_color_respects_reduced_motion() {
    Fixture fixture(kInherit);
    fixture.host->set_reduced_motion(true);
    (void)fixture.run(0.05);
    (void)fixture.host->set_theme("dark");
    check(fixture.frame(0.01).nested_text == 255, "reduced motion shows it in the first frame");
}

} // namespace

int main() {
    inherited_color_follows_the_ancestor();
    inherited_color_retargets_mid_flight();
    inherited_color_follows_a_class_change();
    inherited_color_respects_reduced_motion();
    declared_transitions_run_on_a_theme_switch();
    several_transitions_on_one_node_all_run();
    shorthand_declarations_and_names();
    a_second_switch_retargets_from_what_is_shown();
    reduced_motion_switches_at_once();
    no_transition_switches_at_once();
    return failures == 0 ? 0 : 1;
}
