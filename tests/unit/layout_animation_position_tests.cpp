// SPDX-License-Identifier: MIT
//
// `layout-animation: position` (element-transitions-v1.md section 3.7, ADR-139 decision 1, issue
// #1809 slice 1): a node whose layout origin moves slides from where it was drawn instead of
// jumping, as a paint-only translate. These cases drive the production host frame (AppHost over a
// ManualClock loop, explicit dt, no GPU, no wall clock) and read the pipeline's interpolation view,
// which is what the paint pass draws with. The layout the slide plays over is already final, so the
// node's bounds are asserted at their destination from the first frame.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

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
        tessera::testing::err() << "layout_animation_position: " << message << "\n";
        ++failures;
    }
}

bool near(float actual, float expected, float tolerance = 0.75f) {
    return std::abs(actual - expected) <= tolerance;
}

constexpr std::string_view kSheet =
    ".list { display: flex; flex-direction: column; width: 200px; height: 300px; }\n"
    ".item { height: 40px; layout-animation: position; }\n"
    ".plain { height: 40px; }\n"
    ".sized { height: 40px; layout-animation: size; }\n"
    ".right { display: flex; flex-direction: column; align-items: flex-end; width: 100%; }\n"
    ".chip { width: 50px; height: 40px; layout-animation: all; }\n";

struct Fixture {
    Node root{1};
    Node* list = nullptr;
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    tessera::app::HostConfig config;
    std::uint64_t next_id = 10;

    explicit Fixture(std::string_view list_class = "list") {
        auto list_ptr = std::make_unique<Node>(2);
        list = &root.add_child(std::move(list_ptr));
        list->set_element_kind("div");
        list->set_class_name(std::string(list_class));
        config.width = 320.0f;
        config.height = 400.0f;
    }

    std::unique_ptr<Node> make_item(std::string_view class_name) {
        auto item = std::make_unique<Node>(next_id++);
        item->set_element_kind("div");
        item->set_class_name(std::string(class_name));
        return item;
    }

    Node& add_item(std::string_view class_name = "item") {
        return list->add_child(make_item(class_name));
    }
};

// One host frame as a driver runs it: begin, then end (which clears the frame's dirt).
tessera::app::HostFrame step(tessera::app::AppHost& host, double dt, double alpha) {
    tessera::app::HostFrame frame = host.begin_frame(dt, alpha);
    host.end_frame();
    return frame;
}

void settle(tessera::app::AppHost& host) {
    (void)step(host, 0.0, 1.0);
    (void)step(host, 0.0, 1.0);
    (void)step(host, 0.0, 1.0);
}

// The painted translation of `node` this frame, or zero when the view carries no sample for it.
void painted_offset(tessera::app::AppHost& host, const Node& node, float& x, float& y) {
    x = 0.0f;
    y = 0.0f;
    const tessera::ui::frame::InterpolationPaintView view = host.interpolation_view();
    if (const auto matrix = view.local_transform(node.id())) {
        x = matrix->m[2];
        y = matrix->m[5];
    }
}

float painted_y(tessera::app::AppHost& host, const Node& node) {
    float x = 0.0f;
    float y = 0.0f;
    painted_offset(host, node, x, y);
    return y;
}

// Removing a node moves its later siblings up by its height: each slides from where it was drawn,
// the layout is final at once, and the layout is never marked dirty again by the slide.
void removal_slides_following_siblings() {
    Fixture fixture;
    Node& a = fixture.add_item();
    Node& b = fixture.add_item();
    Node& c = fixture.add_item();
    tessera::app::AppHost host(fixture.root, tessera::ui::style::prepare_stylesheet(kSheet),
                               fixture.loop, fixture.config);
    settle(host);
    check(near(b.bounds().y, 40.0f) && near(c.bounds().y, 80.0f), "the initial layout is stacked");
    check(host.animations().active() == 0, "the first layout starts no slide");

    (void)fixture.list->remove_child(a);
    (void)step(host, 0.0, 1.0);
    check(near(b.bounds().y, 0.0f) && near(c.bounds().y, 40.0f),
          "the layout is final at the commit (hit testing uses it)");
    check(host.animations().active() == 2, "one slide per moved sibling");
    check(near(painted_y(host, b), 40.0f) && near(painted_y(host, c), 40.0f),
          "the commit frame still draws the old positions");

    const tessera::app::HostFrame half = step(host, 0.1, 1.0);
    const float mid = painted_y(host, b);
    check(mid > 1.0f && mid < 39.0f, "half way through the slide the offset is between the ends");
    check(!half.tick.needs_layout, "the slide never marks layout dirty");
    const float later = [&] {
        (void)step(host, 0.05, 1.0);
        return painted_y(host, b);
    }();
    check(later < mid, "the offset shrinks monotonically (ease-out)");

    (void)step(host, 0.2, 1.0);
    check(near(painted_y(host, b), 0.0f) && near(painted_y(host, c), 0.0f),
          "after the duration the node is drawn at its layout position");
    (void)step(host, 0.0, 1.0);
    check(host.animations().active() == 0, "the slide ended and nothing keeps running");
}

// A keyed-list reorder: the node that jumped to the front slides up from the bottom, the nodes it
// passed slide down, and the destination layout is final at once.
void reorder_slides_every_moved_node() {
    Fixture fixture;
    Node& a = fixture.add_item();
    Node& b = fixture.add_item();
    Node& c = fixture.add_item();
    tessera::app::AppHost host(fixture.root, tessera::ui::style::prepare_stylesheet(kSheet),
                               fixture.loop, fixture.config);
    settle(host);

    std::unique_ptr<Node> moved = fixture.list->remove_child(c);
    (void)fixture.list->insert_child(0, std::move(moved));
    (void)step(host, 0.0, 1.0);
    check(near(c.bounds().y, 0.0f) && near(a.bounds().y, 40.0f) && near(b.bounds().y, 80.0f),
          "the reordered layout is final at the commit");
    check(near(painted_y(host, c), 80.0f), "the moved node starts at its old row");
    check(near(painted_y(host, a), -40.0f) && near(painted_y(host, b), -40.0f),
          "the nodes it passed start one row above their new rows");
    (void)step(host, 0.3, 1.0);
    check(near(painted_y(host, c), 0.0f) && near(painted_y(host, a), 0.0f),
          "every slide settles on the layout position");
}

// A move that interrupts a running one starts from the offset on screen, not from the layout
// position the first move was heading to.
void interrupted_move_retargets_from_the_visual_offset() {
    Fixture fixture;
    Node& a = fixture.add_item();
    Node& b = fixture.add_item();
    Node& c = fixture.add_item();
    Node& d = fixture.add_item();
    (void)d;
    tessera::app::AppHost host(fixture.root, tessera::ui::style::prepare_stylesheet(kSheet),
                               fixture.loop, fixture.config);
    settle(host);

    (void)fixture.list->remove_child(a);
    (void)step(host, 0.0, 1.0);
    (void)step(host, 0.1, 1.0);
    const float shown = painted_y(host, c);
    check(shown > 1.0f && shown < 39.0f, "c is mid slide when it is interrupted");

    (void)fixture.list->remove_child(b);
    (void)step(host, 0.0, 1.0);
    // c's layout moved from 40 to 0; it was drawn at 40 + shown above that layout row.
    check(near(painted_y(host, c), 40.0f + shown, 1.0f),
          "the retargeted slide starts from the offset that was on screen");
    check(host.animations().active() == 2, "the interrupted slide was replaced, not stacked");
    (void)step(host, 0.5, 1.0);
    check(near(painted_y(host, c), 0.0f), "the retargeted slide settles at the layout position");
}

// `none` (the initial value) and `size` (parsed, not acting in this slice) never slide.
void other_modes_do_not_slide() {
    Fixture fixture;
    Node& a = fixture.add_item("plain");
    Node& b = fixture.add_item("plain");
    Node& s0 = fixture.add_item("sized");
    Node& s1 = fixture.add_item("sized");
    (void)b;
    (void)s0;
    (void)s1;
    tessera::app::AppHost host(fixture.root, tessera::ui::style::prepare_stylesheet(kSheet),
                               fixture.loop, fixture.config);
    settle(host);
    (void)fixture.list->remove_child(a);
    (void)step(host, 0.0, 1.0);
    check(host.animations().active() == 0, "none and size start no position slide");
}

// Reduced motion applies the final layout at once.
void reduced_motion_lands_at_once() {
    Fixture fixture;
    fixture.config.reduced_motion = true;
    Node& a = fixture.add_item();
    Node& b = fixture.add_item();
    tessera::app::AppHost host(fixture.root, tessera::ui::style::prepare_stylesheet(kSheet),
                               fixture.loop, fixture.config);
    settle(host);
    (void)fixture.list->remove_child(a);
    (void)step(host, 0.0, 1.0);
    check(near(b.bounds().y, 0.0f), "the layout is final");
    check(host.animations().active() == 0, "reduced motion starts no slide");
    check(near(painted_y(host, b), 0.0f), "the node is drawn at its layout position");
}

// A window resize re-lays everything out and lands at once; the next real move still slides.
void window_resize_does_not_slide() {
    Fixture fixture("right");
    Node& chip = fixture.add_item("chip");
    tessera::app::AppHost host(fixture.root, tessera::ui::style::prepare_stylesheet(kSheet),
                               fixture.loop, fixture.config);
    settle(host);
    const float before = chip.bounds().x;
    host.resize(400.0f, 400.0f, 1.0f);
    (void)step(host, 0.0, 1.0);
    check(chip.bounds().x > before + 50.0f, "the resize moved the chip");
    check(host.animations().active() == 0, "a resize starts no slide");

    Node& second = fixture.add_item("chip");
    (void)second;
    (void)fixture.list->remove_child(chip);
    (void)step(host, 0.0, 1.0);
    check(host.animations().active() == 0, "the added chip is a first sighting, not a move");
}

} // namespace

int main() {
    removal_slides_following_siblings();
    reorder_slides_every_moved_node();
    interrupted_move_retargets_from_the_visual_offset();
    other_modes_do_not_slide();
    reduced_motion_lands_at_once();
    window_resize_does_not_slide();
    return failures == 0 ? 0 : 1;
}
