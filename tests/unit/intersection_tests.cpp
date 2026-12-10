// SPDX-License-Identifier: MIT
//
// `intersection` (ADR-110, issue #1527): how much of the target is inside every scrolling
// ancestor's viewport.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/behavior/intersection.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace {

using tessera::ui::Node;
using tessera::ui::behavior::ArgsView;
using tessera::ui::behavior::ArgValue;
using tessera::ui::behavior::Intersection;
using tessera::ui::behavior::make_arg;
using tessera::ui::behavior::Services;
using tessera::ui::behavior::Targets;
using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutReadModel;
using tessera::ui::layout::LayoutResult;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "intersection: " << message << "\n";
        ++failures;
    }
}

// A 100 x 100 scroller at the origin holding one 100 x 40 row at `row_y`.
struct Scene {
    Node root{1};
    Node* scroller = nullptr;
    Node* row = nullptr;
    explicit Scene(float row_y) {
        root.set_bounds({0, 0, 300, 300});
        scroller = &root.add_child(std::make_unique<Node>(2));
        scroller->set_bounds({0, 0, 100, 100});
        scroller->set_scrollable_y(true);
        row = &scroller->add_child(std::make_unique<Node>(3));
        row->set_bounds({0, row_y, 100, 40});
    }
};

void attach(Intersection& behavior, Scene& scene, double threshold = 0.0,
            LayoutReadModel* model = nullptr) {
    const std::array<ArgValue, 1> values{make_arg(threshold)};
    behavior.attach(Targets{std::array<Node*, 1>{scene.row}}, Services{.layout = model},
                    ArgsView{values});
}

void test_fully_inside() {
    Scene scene(10.0f);
    Intersection behavior;
    attach(behavior, scene);
    expect(behavior.outputs()[0].boolean, "a row inside the viewport is visible");
    expect(behavior.outputs()[1].number == 1.0, "and fully intersected");
}

void test_half_inside() {
    Scene scene(80.0f); // 80..120 in a 0..100 viewport: 20 of 40 pixels
    Intersection behavior;
    attach(behavior, scene);
    expect(behavior.outputs()[0].boolean, "a half-visible row is visible");
    expect(behavior.outputs()[1].number == 0.5, "with ratio one half");
}

void test_outside() {
    Scene scene(150.0f);
    Intersection behavior;
    attach(behavior, scene);
    expect(!behavior.outputs()[0].boolean, "a row below the viewport is not visible");
    expect(behavior.outputs()[1].number == 0.0, "ratio zero");
}

void test_threshold() {
    Scene scene(80.0f);
    Intersection behavior;
    attach(behavior, scene, 0.75);
    expect(!behavior.outputs()[0].boolean, "ratio 0.5 is below a 0.75 threshold");
    expect(behavior.outputs()[1].number == 0.5, "the ratio is still reported");
    const std::array<ArgValue, 1> lower{make_arg(0.25)};
    behavior.update(ArgsView{lower});
    expect(behavior.outputs()[0].boolean, "an update with a lower threshold flips it");
}

void test_tick_follows_movement() {
    Scene scene(150.0f);
    Intersection behavior;
    attach(behavior, scene);
    scene.row->set_bounds({0, 10, 100, 40});
    expect(!behavior.outputs()[0].boolean, "a read before the tick is the previous value");
    behavior.tick(0.016);
    expect(behavior.outputs()[0].boolean, "the tick re-reads the geometry");
}

void test_unmeasured_and_detached() {
    Scene scene(10.0f);
    LayoutReadModel model; // nothing published: the row was never measured
    Intersection behavior;
    attach(behavior, scene, 0.0, &model);
    expect(!behavior.outputs()[0].boolean, "an unmeasured target is not visible");
    std::vector<LayoutBox> boxes{LayoutBox{scene.row->id(), {0, 10, 100, 40}}};
    model.publish(LayoutResult{std::move(boxes)}, 1.0f);
    behavior.tick(0.016);
    expect(behavior.outputs()[0].boolean, "measured and inside: visible");
    behavior.detach();
    expect(!behavior.outputs()[0].boolean && behavior.outputs()[1].number == 0.0,
           "detach restores the defaults");
}

} // namespace

int main() {
    test_fully_inside();
    test_half_inside();
    test_outside();
    test_threshold();
    test_tick_follows_movement();
    test_unmeasured_and_detached();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "intersection tests passed\n";
    return 0;
}
