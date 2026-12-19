// SPDX-License-Identifier: MIT
//
// Drag-select autoscroll for static text (issue #1326 tail): a selection drag held at (or past) a
// scroll ancestor's viewport edge steps that ancestor every frame, the endpoint follows the
// content that moved, and release stops it. Deterministic: ManualClock-backed dt values, stub
// metrics, no wall clock. The nearest scroller wins and never chains.

#include "static_selection_bridge.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace {

using tessera::ui::ElementKind;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::PointerButton;
using tessera::ui::PointerKind;
using tessera::ui::StaticSelectionBridge;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "static_selection_autoscroll: " << message << "\n";
    }
    return condition;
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

ComputedStyle styled_font() {
    ComputedStyle style;
    style.set("font-size", "16px");
    return style;
}

PaintData text_payload(std::string_view text) {
    PaintData data;
    data.kind = PaintKind::Text;
    data.text.assign(text);
    return data;
}

// Enough lines that the point under a held pointer resolves deeper into the text as the content
// scrolls up under it.
std::string tall_text() {
    std::string text;
    for (int line = 0; line < 60; ++line) {
        text += "line";
        text += static_cast<char>('0' + line / 10);
        text += static_cast<char>('0' + line % 10);
        text += " abcdefghij\n";
    }
    return text;
}

void press(InputRouter& router, Node& root, float x, float y) {
    InputEvent event;
    event.type = InputEventType::PointerDown;
    event.x = x;
    event.y = y;
    event.pointer_id = 1;
    event.button = PointerButton::Left;
    event.is_primary = true;
    event.timestamp_s = 1.0;
    (void)router.dispatch(root, event);
}

void move(InputRouter& router, Node& root, float x, float y) {
    InputEvent event;
    event.type = InputEventType::PointerMove;
    event.x = x;
    event.y = y;
    event.pointer_id = 1;
    event.button = PointerButton::Left;
    event.is_primary = true;
    event.timestamp_s = 1.1;
    (void)router.dispatch(root, event);
}

void release(InputRouter& router, Node& root, float x, float y) {
    InputEvent event;
    event.type = InputEventType::PointerUp;
    event.x = x;
    event.y = y;
    event.pointer_id = 1;
    event.button = PointerButton::Left;
    event.is_primary = true;
    event.timestamp_s = 1.2;
    (void)router.dispatch(root, event);
}

struct Fixture {
    Node root{1};
    Node* scroller = nullptr; // id 2
    Node* text = nullptr;     // id 3
    StubStyles styles;
    StyleProvider* styles_slot = &styles;
    const tessera::ui::paint::PaintTextMetricsSource* metrics_slot = nullptr;
    tessera::hal::MemoryClipboard clipboard;
    StaticSelectionBridge bridge{};
    InputRouter router;

    Fixture() {
        root.set_bounds({0, 0, 400, 200});
        scroller = add_scroller(2, {0, 0, 300, 100}, 300.0f, 1000.0f);
        text = add_text(*scroller, 3, {0, 0, 300, 800});
        styles.set(2, styled_font());
        styles.set(3, styled_font());
        bridge = tessera::ui::make_static_selection_bridge(&styles_slot, &metrics_slot, &clipboard);
        router.set_static_selection_bridge(bridge);
    }
    ~Fixture() {
        router.set_static_selection_bridge({});
        tessera::ui::destroy_static_selection_bridge(bridge);
    }

    Node* add_scroller(NodeId id, tessera::rendering::rhi::Rect bounds, float content_width,
                       float content_height) {
        auto owner = std::make_unique<Node>(id);
        Node* node = owner.get();
        node->set_bounds(bounds);
        node->set_scrollable_y(true);
        node->set_content_size(content_width, content_height);
        root.add_child(std::move(owner));
        return node;
    }

    Node* add_text(Node& parent, NodeId id, tessera::rendering::rhi::Rect bounds) {
        auto owner = std::make_unique<Node>(id);
        Node* node = owner.get();
        node->set_element_kind(ElementKind::Text);
        node->set_bounds(bounds);
        node->set_paint_data(text_payload(tall_text()));
        parent.add_child(std::move(owner));
        return node;
    }

    bool step(double dt) {
        return tessera::ui::step_static_selection_autoscroll(bridge, root, dt);
    }
};

// A drag held in the bottom edge zone scrolls the container and extends the endpoint into the
// content the scroll revealed; release stops the scroll and the final offset stays put.
bool edge_drag_autoscrolls() {
    Fixture fixture;
    press(fixture.router, fixture.root, 10.0f, 10.0f);
    move(fixture.router, fixture.root, 10.0f, 95.0f);
    const std::size_t before = tessera::ui::detail::selection_for_test(fixture.bridge).end;
    if (!expect(fixture.scroller->scroll_y() == 0.0f, "the drag itself does not scroll") ||
        !expect(tessera::ui::detail::selection_for_test(fixture.bridge).readable(),
                "the drag started a selection")) {
        return false;
    }
    int steps = 0;
    while (steps < 10 && fixture.step(1.0 / 60.0)) {
        ++steps;
    }
    if (!expect(steps > 0, "holding at the edge requests frames") ||
        !expect(fixture.scroller->scroll_y() > 0.0f, "the scroller moved while held") ||
        !expect(tessera::ui::detail::selection_for_test(fixture.bridge).end > before,
                "the endpoint followed the newly revealed content")) {
        return false;
    }
    release(fixture.router, fixture.root, 10.0f, 95.0f);
    const float stopped = fixture.scroller->scroll_y();
    return expect(!fixture.step(1.0 / 60.0), "release stops the autoscroll") &&
           expect(fixture.scroller->scroll_y() == stopped,
                  "the offset stays where release left it");
}

// A drag held in the middle of the viewport does not scroll.
bool middle_drag_does_not_scroll() {
    Fixture fixture;
    press(fixture.router, fixture.root, 10.0f, 10.0f);
    move(fixture.router, fixture.root, 10.0f, 50.0f);
    const bool stepped = fixture.step(1.0 / 60.0);
    return expect(!stepped, "no autoscroll away from an edge") &&
           expect(fixture.scroller->scroll_y() == 0.0f, "the middle drag leaves the offset");
}

// Nested scrollers: the nearest containing scroller moves, never the outer chain.
bool nearest_scroller_wins() {
    Fixture fixture;
    // Put a second, inner scroller around the text.
    auto inner_owner = std::make_unique<Node>(4);
    Node* inner = inner_owner.get();
    inner->set_bounds({0, 0, 300, 100});
    inner->set_scrollable_y(true);
    inner->set_content_size(300.0f, 800.0f);
    fixture.root.add_child(std::move(inner_owner));
    auto text_owner = std::make_unique<Node>(5);
    Node* text = text_owner.get();
    text->set_element_kind(ElementKind::Text);
    text->set_bounds({0, 0, 300, 700});
    text->set_paint_data(text_payload(tall_text()));
    inner->add_child(std::move(text_owner));
    fixture.styles.set(4, styled_font());
    fixture.styles.set(5, styled_font());

    press(fixture.router, fixture.root, 10.0f, 10.0f);
    move(fixture.router, fixture.root, 10.0f, 95.0f);
    for (int i = 0; i < 4; ++i) {
        (void)fixture.step(1.0 / 60.0);
    }
    return expect(inner->scroll_y() > 0.0f, "the nearest scroller moves") &&
           expect(fixture.scroller->scroll_y() == 0.0f, "the outer scroller does not chain");
}

} // namespace

int main() {
    if (!edge_drag_autoscrolls() || !middle_drag_does_not_scroll() || !nearest_scroller_wins()) {
        return 1;
    }
    tessera::testing::out() << "static_selection_autoscroll: ok\n";
    return 0;
}
