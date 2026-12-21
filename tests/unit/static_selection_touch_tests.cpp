// SPDX-License-Identifier: MIT
//
// Touch selection handles and long-press word selection for static text (issue #1326 tail, G-02):
// handles paint only with a readable selection, a touch press on the 44 dp target drags exactly
// one endpoint (the anchor stays), and a pump LongPress selects the word under the point with the
// same boundaries a double-click uses. Deterministic stub metrics; no wall clock.

#include "static_selection_bridge.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/text_field_geometry.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::ElementKind;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputPump;
using tessera::ui::InputRouter;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::PointerButton;
using tessera::ui::PointerKind;
using tessera::ui::StaticSelectionBridge;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "static_selection_touch: " << message << "\n";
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

class CountingSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {}
    void fill_rounded_rect(const Rect&, const Color&, float) override {
        ++rounded;
    }
    int rounded = 0;
};

struct Fixture {
    Node root{1};
    Node* label = nullptr; // id 2: "hello brave world"
    StubStyles styles;
    StyleProvider* styles_slot = &styles;
    const tessera::ui::paint::PaintTextMetricsSource* metrics_slot = nullptr;
    tessera::hal::MemoryClipboard clipboard;
    StaticSelectionBridge bridge{};
    InputRouter router;

    Fixture() {
        root.set_bounds({0, 0, 400, 200});
        auto owner = std::make_unique<Node>(2);
        label = owner.get();
        label->set_element_kind(ElementKind::Text);
        label->set_bounds({0, 20, 300, 24});
        label->set_paint_data(text_payload("hello brave world"));
        root.add_child(std::move(owner));
        styles.set(2, styled_font());
        bridge = tessera::ui::make_static_selection_bridge(&styles_slot, &metrics_slot, &clipboard);
        router.set_static_selection_bridge(bridge);
    }
    ~Fixture() {
        router.set_static_selection_bridge({});
        tessera::ui::destroy_static_selection_bridge(bridge);
    }

    void event(InputEventType type, float x, float y, std::uint32_t pointer_id = 1,
               PointerKind kind = PointerKind::Mouse, double t = 1.0) {
        InputEvent input;
        input.type = type;
        input.x = x;
        input.y = y;
        input.pointer_id = pointer_id;
        input.button = PointerButton::Left;
        input.is_primary = true;
        input.pointer_kind = kind;
        input.timestamp_s = t;
        (void)router.dispatch(root, input);
    }

    tessera::ui::paint::CaretBox handle_center(std::size_t offset) {
        const auto caret = tessera::ui::paint::text_field_caret_box(
            *label, styled_font(), label->world_bounds(), offset, nullptr, 1.0f);
        return tessera::ui::paint::selection_handle_box(*caret);
    }
};

// The settled range's handles paint two dots; clearing the selection paints none.
bool handles_paint_with_selection_only() {
    Fixture fixture;
    CountingSink empty;
    (void)tessera::ui::paint::paint_scene(fixture.root, fixture.styles, empty);
    if (!expect(empty.rounded == 0, "no handles without a selection")) {
        return false;
    }
    // A mouse selection shows no grab dots: they are a touch affordance.
    fixture.event(InputEventType::PointerDown, 50.0f, 30.0f, 0);
    fixture.event(InputEventType::PointerMove, 150.0f, 30.0f, 0);
    fixture.event(InputEventType::PointerUp, 150.0f, 30.0f, 0);
    CountingSink mouse;
    (void)tessera::ui::paint::paint_scene(fixture.root, fixture.styles, mouse);
    if (!expect(fixture.router.static_selection().readable() && mouse.rounded == 0,
                "a mouse drag selects text and paints no handles")) {
        return false;
    }
    fixture.event(InputEventType::PointerDown, 50.0f, 30.0f, 1, PointerKind::Touch, 5.0);
    fixture.event(InputEventType::PointerMove, 150.0f, 30.0f, 1, PointerKind::Touch, 5.1);
    fixture.event(InputEventType::PointerUp, 150.0f, 30.0f, 1, PointerKind::Touch, 5.2);
    if (!expect(fixture.router.static_selection().readable(), "the drag selected text")) {
        return false;
    }
    CountingSink selected;
    (void)tessera::ui::paint::paint_scene(fixture.root, fixture.styles, selected);
    if (!expect(selected.rounded == 2, "a readable touch selection paints two handles")) {
        return false;
    }
    // A press away from the label replaces the selection with nothing, so the dots go too.
    fixture.event(InputEventType::PointerDown, 350.0f, 150.0f);
    fixture.event(InputEventType::PointerUp, 350.0f, 150.0f);
    CountingSink cleared;
    (void)tessera::ui::paint::paint_scene(fixture.root, fixture.styles, cleared);
    return expect(cleared.rounded == 0, "clearing the selection clears the handles");
}

// A touch press inside the 44 dp target of the end handle moves only the end; the start stays.
bool handle_drag_moves_one_endpoint() {
    Fixture fixture;
    fixture.event(InputEventType::PointerDown, 50.0f, 30.0f, 1, PointerKind::Touch);
    fixture.event(InputEventType::PointerMove, 150.0f, 30.0f, 1, PointerKind::Touch);
    fixture.event(InputEventType::PointerUp, 150.0f, 30.0f, 1, PointerKind::Touch);
    const auto before = fixture.router.static_selection();
    if (!expect(before.readable(), "the drag selected text")) {
        return false;
    }
    const tessera::ui::paint::CaretBox dot = fixture.handle_center(before.end);
    const float center_x = dot.x + dot.width * 0.5f;
    const float center_y = dot.y + dot.height * 0.5f;
    // 12 px below the dot center: outside the 12 dp visual, inside the 44 dp touch target.
    fixture.event(InputEventType::PointerDown, center_x, center_y + 12.0f, 2, PointerKind::Touch);
    if (!expect(fixture.router.static_selection().begin == before.begin &&
                    fixture.router.static_selection().end == before.end,
                "grabbing a handle leaves the settled range in place")) {
        return false;
    }
    fixture.event(InputEventType::PointerMove, center_x - 40.0f, center_y + 12.0f, 2,
                  PointerKind::Touch);
    const auto after = fixture.router.static_selection();
    fixture.event(InputEventType::PointerUp, center_x - 40.0f, center_y + 12.0f, 2,
                  PointerKind::Touch);
    return expect(after.readable(), "the handle drag keeps a readable range") &&
           expect(after.begin == before.begin, "the anchor endpoint did not move") &&
           expect(after.end < before.end, "the grabbed endpoint moved");
}

// The pump translates a won long-press into the word under the point, even with no handler.
bool long_press_selects_word() {
    Fixture fixture;
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    InputPump pump;
    pump.enable_gestures();
    pump.router().set_static_selection_bridge(fixture.bridge);

    InputEvent down;
    down.type = InputEventType::PointerDown;
    down.x = 60.0f; // inside "brave" under the stub advances
    down.y = 30.0f;
    down.pointer_id = 1;
    down.button = PointerButton::Left;
    down.is_primary = true;
    down.pointer_kind = PointerKind::Touch;
    down.timestamp_s = 0.0;
    pump.queue().push(down);
    pump.pump(fixture.root, loop);
    pump.tick(0.6);

    const auto range = pump.router().static_selection();
    pump.router().set_static_selection_bridge({});
    if (!expect(range.readable(), "the long press selected the word")) {
        return false;
    }
    const std::string_view selected(fixture.label->paint_data()->text.data() + range.begin,
                                    range.end - range.begin);
    return expect(selected == "brave", "the selected bytes are the word under the point");
}

} // namespace

int main() {
    if (!handles_paint_with_selection_only() || !handle_drag_moves_one_endpoint() ||
        !long_press_selects_word()) {
        return 1;
    }
    tessera::testing::out() << "static_selection_touch: ok\n";
    return 0;
}
