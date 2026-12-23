// SPDX-License-Identifier: MIT
//
// `layout-animation: size` (element-transitions-v1.md section 3.7, ADR-139 decision 1, issue #1809
// slice 2): a node whose used width or height changes grows or shrinks to its new size instead of
// jumping, and the siblings reflow with it every tick. These cases drive the production host frame
// (AppHost over a ManualClock loop, explicit dt, no GPU, no wall clock) and read the laid-out
// bounds, which is what hit testing and the paint pass use. The slice 1 position cases live in
// layout_animation_position_tests.cpp and are unchanged.

#include "tessera/app/host.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace {

using tessera::ui::Node;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "layout_animation_size: " << message << "\n";
        ++failures;
    }
}

bool near(float actual, float expected, float tolerance = 0.75f) {
    return std::abs(actual - expected) <= tolerance;
}

constexpr std::string_view kSheet =
    ".list { display: flex; flex-direction: column; width: 200px; height: 300px; }\n"
    ".small { height: 40px; layout-animation: size; }\n"
    ".big { height: 120px; layout-animation: size; }\n"
    ".open { height: 100px; layout-animation: size; }\n"
    ".shut { height: 0px; layout-animation: size; }\n"
    ".toast { display: flex; height: 40px; transition: display 200ms allow-discrete; }\n"
    ".toast.gone { display: none; }\n"
    ".box { display: flex; flex-direction: column; height: 200px; }\n"
    ".row { height: 40px; }\n"
    ".inner { height: 50%; }\n"
    ".fluid { display: flex; flex-direction: column; width: 100%; }\n"
    ".half { width: 50%; height: 40px; layout-animation: size; }\n"
    "@keyframes widen { from { width: 10px; } to { width: 100px; } }\n"
    ".plain-anim { width: 50px; height: 40px; animation: widen 1s linear forwards; }\n"
    ".size-anim { width: 50px; height: 40px; layout-animation: size;"
    " animation: widen 1s linear forwards; }\n";

struct Fixture {
    Node root{1};
    Node* list = nullptr;
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    tessera::app::HostConfig config;
    tessera::diagnostics::Logger logger;
    tessera::diagnostics::MemoryLogSink sink{64};
    std::uint64_t next_id = 10;

    explicit Fixture(std::string_view list_class = "list") {
        auto list_ptr = std::make_unique<Node>(2);
        list = &root.add_child(std::move(list_ptr));
        list->set_element_kind("div");
        list->set_class_name(std::string(list_class));
        config.width = 320.0f;
        config.height = 400.0f;
        logger.add_sink(sink);
        config.logger = &logger;
    }

    Node& add(std::string_view class_name, Node* parent = nullptr) {
        auto item = std::make_unique<Node>(next_id++);
        item->set_element_kind("div");
        item->set_class_name(std::string(class_name));
        return (parent != nullptr ? *parent : *list).add_child(std::move(item));
    }

    [[nodiscard]] int reported(std::string_view code) const {
        int count = 0;
        for (const auto& record : sink.records()) {
            count += record.message == code ? 1 : 0;
        }
        return count;
    }
};

void step(tessera::app::AppHost& host, double dt) {
    (void)host.begin_frame(dt, 1.0);
    host.end_frame();
}

void settle(tessera::app::AppHost& host) {
    step(host, 0.0);
    step(host, 0.0);
    step(host, 0.0);
}

tessera::app::AppHost make_host(Fixture& fixture) {
    return tessera::app::AppHost(fixture.root, tessera::ui::style::prepare_stylesheet(kSheet),
                                 fixture.loop, fixture.config);
}

// The node grows from where it was drawn to its new height; a child with a percentage height and a
// later sibling follow it each tick, and the final layout is the natural one.
void grow_tweens_height_and_reflows_children() {
    Fixture fixture;
    Node& item = fixture.add("small");
    Node& inner = fixture.add("inner", &item);
    Node& below = fixture.add("row");
    tessera::app::AppHost host = make_host(fixture);
    settle(host);
    check(near(item.bounds().height, 40.0f) && near(below.bounds().y, 40.0f), "initial layout");

    item.set_class_name("big");
    step(host, 0.0);
    check(near(item.bounds().height, 40.0f), "the commit frame still shows the old height");
    check(near(item.bounds().width, 200.0f), "the other axis is untouched");

    step(host, 0.1);
    const float mid = item.bounds().height;
    check(mid > 41.0f && mid < 119.0f, "half way the height is between the ends");
    check(near(below.bounds().y, mid), "the sibling below follows the animated height");
    check(near(inner.bounds().height, mid * 0.5f, 1.0f), "the child's percentage height follows");
    step(host, 0.05);
    check(item.bounds().height > mid, "the height keeps growing (ease-out)");

    step(host, 0.2);
    step(host, 0.0);
    check(near(item.bounds().height, 120.0f) && near(below.bounds().y, 120.0f),
          "after the duration the node has its natural size");
    check(near(inner.bounds().height, 60.0f, 1.0f), "and the child its natural size");
    step(host, 0.2);
    check(near(item.bounds().height, 120.0f), "nothing keeps running");
}

// A `display` transition with `allow-discrete` keeps the box, so the siblings move only when it
// ends (issue #1313); no `layout-animation` is needed.
void display_exit_keeps_the_box_until_the_end() {
    Fixture fixture;
    Node& item = fixture.add("toast");
    Node& below = fixture.add("row");
    tessera::app::AppHost host = make_host(fixture);
    settle(host);
    check(near(below.bounds().y, 40.0f), "display: initial layout");

    item.set_class_name("toast gone");
    step(host, 0.0);
    check(near(item.bounds().height, 40.0f) && near(below.bounds().y, 40.0f),
          "display: the exit's first frame keeps the box");
    step(host, 0.1);
    check(near(below.bounds().y, 40.0f) && !item.style_hidden(), "display: still there mid-run");
    step(host, 0.15);
    step(host, 0.0);
    check(near(below.bounds().y, 0.0f) && item.style_hidden(), "display: gone when it ends");
}

// A collapse to zero height reflows the later siblings smoothly up to their final place.
void shrink_to_zero_reflows_siblings() {
    Fixture fixture;
    Node& item = fixture.add("open");
    Node& below = fixture.add("row");
    tessera::app::AppHost host = make_host(fixture);
    settle(host);
    check(near(below.bounds().y, 100.0f), "initial layout");

    item.set_class_name("shut");
    step(host, 0.0);
    check(near(below.bounds().y, 100.0f), "the commit frame still shows the old layout");
    step(host, 0.1);
    const float mid = item.bounds().height;
    check(mid > 1.0f && mid < 99.0f, "half way the node is partly collapsed");
    check(near(below.bounds().y, mid), "the sibling slides up with the collapsing edge");
    float last = mid;
    for (int i = 0; i < 4; ++i) {
        step(host, 0.025);
        check(item.bounds().height <= last + 0.01f, "the height only shrinks");
        last = item.bounds().height;
    }
    step(host, 0.2);
    step(host, 0.0);
    check(near(item.bounds().height, 0.0f) && near(below.bounds().y, 0.0f),
          "the node ends collapsed and the sibling at the top");
}

// A change that interrupts a running tween starts from the size on screen.
void interruption_retargets_from_the_shown_size() {
    Fixture fixture;
    Node& item = fixture.add("small");
    tessera::app::AppHost host = make_host(fixture);
    settle(host);

    item.set_class_name("big");
    step(host, 0.0);
    step(host, 0.1);
    const float shown = item.bounds().height;
    check(shown > 41.0f && shown < 119.0f, "mid tween");

    item.set_class_name("small");
    step(host, 0.0);
    check(near(item.bounds().height, shown, 1.0f),
          "the retargeted tween starts from the size that was on screen");
    step(host, 0.05);
    check(item.bounds().height < shown, "and heads for the new target");
    step(host, 0.5);
    step(host, 0.0);
    check(near(item.bounds().height, 40.0f), "it settles on the new natural size");
}

// A node over the laid-out budget snaps to its final size, the nodes within it still animate.
void over_budget_node_snaps_with_a_diagnostic() {
    Fixture fixture("fluid");
    fixture.config.layout_animation_max_nodes = 5;
    Node& first = fixture.add("small");
    Node& other_list = fixture.add("box");
    Node& second = fixture.add("small", &other_list);
    tessera::app::AppHost host = make_host(fixture);
    settle(host);

    // The first parent subtree (the outer list, 4 nodes) fits the budget of 5; the second (the
    // inner list, 2 nodes) does not fit beside it.
    first.set_class_name("big");
    second.set_class_name("big");
    step(host, 0.0);
    step(host, 0.1);
    check(first.bounds().height > 41.0f && first.bounds().height < 119.0f,
          "the node within the budget animates");
    check(near(second.bounds().height, 120.0f), "the node over the budget snaps to its final size");
    check(fixture.reported("TESSERA_ANIM_LAYOUT_BUDGET") == 1, "the snap is reported once");
    step(host, 0.5);
    check(near(first.bounds().height, 120.0f), "the animated node still arrives");
}

// `layoutAnimationMaxNodes: 0` turns size animation off.
void zero_budget_turns_size_animation_off() {
    Fixture fixture;
    fixture.config.layout_animation_max_nodes = 0;
    Node& item = fixture.add("small");
    tessera::app::AppHost host = make_host(fixture);
    settle(host);
    item.set_class_name("big");
    step(host, 0.0);
    check(near(item.bounds().height, 120.0f), "the new size lands at once");
}

// Reduced motion and low power apply the final layout at once.
void reduced_motion_and_low_power_land_at_once() {
    for (int mode = 0; mode < 2; ++mode) {
        Fixture fixture;
        fixture.config.reduced_motion = mode == 0;
        fixture.config.low_power = mode == 1;
        Node& item = fixture.add("small");
        Node& below = fixture.add("row");
        tessera::app::AppHost host = make_host(fixture);
        settle(host);
        item.set_class_name("big");
        step(host, 0.0);
        check(near(item.bounds().height, 120.0f) && near(below.bounds().y, 120.0f),
              mode == 0 ? "reduced motion lands at once" : "low power drops the size tween");
    }
}

// A window resize that changes a node's size lands at once, and a later change still animates.
void window_resize_does_not_tween() {
    Fixture fixture("fluid");
    Node& half = fixture.add("half");
    tessera::app::AppHost host = make_host(fixture);
    settle(host);
    check(near(half.bounds().width, 160.0f), "initial width is half of the window");
    host.resize(400.0f, 400.0f, 1.0f);
    step(host, 0.0);
    check(near(half.bounds().width, 200.0f), "the resize lands at once");
    step(host, 0.1);
    check(near(half.bounds().width, 200.0f), "and nothing animates afterwards");
}

// A CSS animation of a layout property runs on a `size` node and is ignored, with one diagnostic,
// on a node that did not opt in.
void css_layout_animation_needs_the_opt_in() {
    Fixture fixture;
    Node& plain = fixture.add("plain-anim");
    Node& sized = fixture.add("size-anim");
    tessera::app::AppHost host = make_host(fixture);
    settle(host);
    step(host, 0.5);
    step(host, 0.0);
    check(near(plain.bounds().width, 50.0f),
          "the animation of width is ignored without the opt-in");
    check(sized.bounds().width > 20.0f && sized.bounds().width < 90.0f &&
              !near(sized.bounds().width, 50.0f, 1.0f),
          "the animation of width runs on a size node");
    check(fixture.reported("TESSERA_ANIM_LAYOUT_PROPERTY") == 1,
          "the ignored animation is reported once");
    step(host, 1.0);
    step(host, 0.0);
    check(near(sized.bounds().width, 100.0f), "the size node ends on the fill value");
}

} // namespace

int main() {
    grow_tweens_height_and_reflows_children();
    display_exit_keeps_the_box_until_the_end();
    shrink_to_zero_reflows_siblings();
    interruption_retargets_from_the_shown_size();
    over_budget_node_snaps_with_a_diagnostic();
    zero_budget_turns_size_animation_off();
    reduced_motion_and_low_power_land_at_once();
    window_resize_does_not_tween();
    css_layout_animation_needs_the_opt_in();
    return failures == 0 ? 0 : 1;
}
