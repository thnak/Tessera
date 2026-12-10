// SPDX-License-Identifier: MIT
//
// `element_size` (ADR-110, ADR-041, issue #1527): the target's border box as width and height.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/behavior/element_size.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace {

using tessera::ui::Node;
using tessera::ui::behavior::ArgsView;
using tessera::ui::behavior::ElementSize;
using tessera::ui::behavior::OutputValue;
using tessera::ui::behavior::Services;
using tessera::ui::behavior::Targets;
using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutReadModel;
using tessera::ui::layout::LayoutResult;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "element_size: " << message << "\n";
        ++failures;
    }
}

void publish(LayoutReadModel& model, const Node& root, const Node& target, float width,
             float height) {
    std::vector<LayoutBox> boxes;
    boxes.push_back(LayoutBox{root.id(), {0, 0, 400, 400}});
    boxes.push_back(LayoutBox{target.id(), {0, 0, width, height}});
    model.publish(LayoutResult{std::move(boxes)}, 1.0f);
}

struct Scene {
    Node root{1};
    Node* target = nullptr;
    Scene() {
        root.set_bounds({0, 0, 400, 400});
        target = &root.add_child(std::make_unique<Node>(2));
    }
};

void test_reports_border_box() {
    Scene scene;
    LayoutReadModel model;
    publish(model, scene.root, *scene.target, 120.0f, 48.0f);
    ElementSize behavior;
    behavior.attach(Targets{std::array<Node*, 1>{scene.target}}, Services{.layout = &model},
                    ArgsView{});
    const auto outputs = behavior.outputs();
    expect(outputs.size() == 2, "two outputs");
    expect(outputs[0].kind == OutputValue::Kind::Number && outputs[0].number == 120.0, "width");
    expect(outputs[1].number == 48.0, "height");
}

void test_tick_follows_the_next_layout_pass() {
    Scene scene;
    LayoutReadModel model;
    publish(model, scene.root, *scene.target, 120.0f, 48.0f);
    ElementSize behavior;
    behavior.attach(Targets{std::array<Node*, 1>{scene.target}}, Services{.layout = &model},
                    ArgsView{});
    publish(model, scene.root, *scene.target, 200.0f, 60.0f);
    expect(behavior.outputs()[0].number == 120.0, "a read before the tick is the previous value");
    behavior.tick(0.016);
    expect(behavior.outputs()[0].number == 200.0 && behavior.outputs()[1].number == 60.0,
           "the tick re-reads the published boxes");
}

void test_unmeasured_and_detached_report_zero() {
    Scene scene;
    ElementSize no_model;
    no_model.attach(Targets{std::array<Node*, 1>{scene.target}}, Services{}, ArgsView{});
    expect(no_model.outputs()[0].number == 0.0, "no model reports 0");

    LayoutReadModel model;
    ElementSize unmeasured;
    unmeasured.attach(Targets{std::array<Node*, 1>{scene.target}}, Services{.layout = &model},
                      ArgsView{});
    expect(unmeasured.outputs()[0].number == 0.0, "an unmeasured target reports 0");

    publish(model, scene.root, *scene.target, 10.0f, 10.0f);
    ElementSize detached;
    detached.attach(Targets{std::array<Node*, 1>{scene.target}}, Services{.layout = &model},
                    ArgsView{});
    detached.detach();
    detached.tick(1.0);
    expect(detached.outputs()[0].number == 0.0, "a detached behavior stays at the default");
}

void test_missing_target_attaches_nothing() {
    Scene scene;
    LayoutReadModel model;
    publish(model, scene.root, *scene.target, 10.0f, 10.0f);
    ElementSize behavior;
    behavior.attach(Targets{std::array<Node*, 1>{nullptr}}, Services{.layout = &model}, ArgsView{});
    behavior.tick(1.0);
    expect(behavior.outputs()[0].number == 0.0, "an unresolved target attaches nothing");
}

} // namespace

int main() {
    test_reports_border_box();
    test_tick_follows_the_next_layout_pass();
    test_unmeasured_and_detached_report_zero();
    test_missing_target_attaches_nothing();
    if (failures != 0) {
        tessera::testing::err() << "element_size: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "element_size: ok\n";
    return 0;
}
