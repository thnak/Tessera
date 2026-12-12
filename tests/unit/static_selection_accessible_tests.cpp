// SPDX-License-Identifier: MIT
//
// The accessibility-facing selection bridge (issue #1326 tail T3b): the describe hook turns the
// settled static selection into per-node byte segments plus a caret, validated against the live
// scene by construction serial; the set hook installs an AT-SPI caret/range request through the
// same controller the pointer paths use. Deterministic stub metrics, no wall clock.

#include "static_selection_bridge.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace {

using tessera::ui::ElementKind;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Modifier;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::PointerButton;
using tessera::ui::StaticSelectionBridge;
using tessera::ui::StaticSelectionSnapshot;
using tessera::ui::UserSelect;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "static_selection_accessible: " << message << "\n";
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

PaintData text_payload(std::string_view text) {
    PaintData data;
    data.kind = PaintKind::Text;
    data.text.assign(text);
    return data;
}

struct Fixture {
    Node root{1};
    Node* label = nullptr; // id 2: "hello brave world" (17 bytes)
    Node* other = nullptr; // id 3: "second label"

    StubStyles styles;
    StyleProvider* styles_slot = &styles;
    const tessera::ui::paint::PaintTextMetricsSource* metrics_slot = nullptr;
    tessera::hal::MemoryClipboard clipboard;
    StaticSelectionBridge bridge{};
    InputRouter router;

    Fixture() {
        root.set_bounds({0, 0, 400, 200});
        label = add_text(2, {0, 0, 300, 24}, "hello brave world");
        other = add_text(3, {0, 40, 300, 24}, "second label");
        styles.set(2, styled({{"font-size", "16px"}}));
        styles.set(3, styled({{"font-size", "16px"}}));
        bridge = tessera::ui::make_static_selection_bridge(&styles_slot, &metrics_slot, &clipboard);
        router.set_static_selection_bridge(bridge);
    }
    ~Fixture() {
        router.set_static_selection_bridge({});
        tessera::ui::destroy_static_selection_bridge(bridge);
    }

    static ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
        ComputedStyle style;
        for (const auto& [property, value] : values) {
            style.set(property, value);
        }
        return style;
    }

    Node* add_text(NodeId id, tessera::rendering::rhi::Rect bounds, std::string_view text) {
        auto owner = std::make_unique<Node>(id);
        Node* node = owner.get();
        node->set_element_kind(ElementKind::Text);
        node->set_bounds(bounds);
        node->set_paint_data(text_payload(text));
        root.add_child(std::move(owner));
        return node;
    }

    void press(float x, float y, double t) {
        dispatch(InputEventType::PointerDown, x, y, t);
    }
    void move(float x, float y, double t) {
        dispatch(InputEventType::PointerMove, x, y, t);
    }
    void release(float x, float y, double t) {
        dispatch(InputEventType::PointerUp, x, y, t);
    }
    void dispatch(InputEventType type, float x, float y, double t) {
        InputEvent event;
        event.type = type;
        event.x = x;
        event.y = y;
        event.pointer_id = 1;
        event.button = PointerButton::Left;
        event.is_primary = true;
        event.timestamp_s = t;
        (void)router.dispatch(root, event);
    }

    // World x whose press caret lands on `offset`, by bisection through the real router, exactly
    // as `static_selection_tests` does (the stub metrics give each byte a fixed advance).
    float x_for_offset(Node& node, std::size_t offset, float y) {
        float low = node.world_bounds().x;
        float high = low + node.world_bounds().width;
        double t = 1000.0;
        auto caret_at_x = [&](float x) -> std::size_t {
            press(x, y, t);
            release(x, y, t + 0.01);
            t += 1.0;
            if (const auto& data = node.paint_data(); data && data->decoration()) {
                return data->decoration()->caret_byte_offset;
            }
            return router.static_selection().begin;
        };
        for (int step = 0; step < 40; ++step) {
            const float mid = (low + high) * 0.5f;
            if (caret_at_x(mid) < offset) {
                low = mid;
            } else {
                high = mid;
            }
        }
        return high;
    }

    bool describe(StaticSelectionSnapshot& out) {
        return bridge.describe_selection(bridge.user, root, out);
    }
};

bool test_click_caret_is_described() {
    Fixture fixture;
    const float x0 = fixture.x_for_offset(*fixture.label, 0, 12.0f);
    fixture.press(x0, 12.0f, 10.0);
    fixture.release(x0, 12.0f, 10.1);
    StaticSelectionSnapshot snapshot;
    bool ok = expect(fixture.describe(snapshot), "a click selection is describable");
    ok = expect(snapshot.count == 0, "a collapsed caret selects no bytes") && ok;
    ok = expect(snapshot.has_caret && snapshot.caret_node == fixture.label->id(),
                "the caret names the clicked node") &&
         ok;
    ok = expect(snapshot.caret == 0, "and its byte offset") && ok;
    return ok;
}

bool test_drag_segment_is_described() {
    Fixture fixture;
    const float x2 = fixture.x_for_offset(*fixture.label, 2, 12.0f);
    const float x8 = fixture.x_for_offset(*fixture.label, 8, 12.0f);
    fixture.press(x2, 12.0f, 10.0);
    fixture.move(x8, 12.0f, 10.1);
    fixture.release(x8, 12.0f, 10.2);
    const auto settled = fixture.router.static_selection();
    StaticSelectionSnapshot snapshot;
    bool ok = expect(fixture.describe(snapshot), "a drag selection is describable");
    ok = expect(settled.readable() && settled.node == fixture.label->id(),
                "the router settled a readable range") &&
         ok;
    ok = expect(snapshot.count == 1, "one node, one segment") && ok;
    ok = expect(snapshot.segments[0].node == fixture.label->id(), "segment names the label") && ok;
    ok = expect(snapshot.segments[0].serial == fixture.label->serial(),
                "segment carries the live construction serial") &&
         ok;
    ok = expect(snapshot.segments[0].begin == settled.begin &&
                    snapshot.segments[0].end == settled.end,
                "segment matches the settled byte range") &&
         ok;
    ok = expect(snapshot.has_caret && snapshot.caret_node == fixture.label->id() &&
                    snapshot.caret == settled.end,
                "the caret sits at the range end") &&
         ok;
    return ok;
}

bool test_select_all_reports_one_segment_per_node() {
    Fixture fixture;
    const auto range = fixture.bridge.select_all(fixture.bridge.user, fixture.root, 0);
    StaticSelectionSnapshot snapshot;
    bool ok = expect(range.readable(), "select-all installs a readable extent") &&
              expect(fixture.describe(snapshot), "the extent is describable");
    ok = expect(snapshot.count == 2, "both text nodes are segments") && ok;
    ok = expect(snapshot.segments[0].node == fixture.label->id() &&
                    snapshot.segments[0].begin == 0 && snapshot.segments[0].end == 17,
                "the first segment is the whole first label") &&
         ok;
    ok = expect(snapshot.segments[1].node == fixture.other->id() &&
                    snapshot.segments[1].begin == 0 && snapshot.segments[1].end == 12,
                "the second segment is the whole second label") &&
         ok;
    ok = expect(snapshot.has_caret && snapshot.caret_node == fixture.other->id() &&
                    snapshot.caret == 12,
                "the caret names the last covered node") &&
         ok;
    return ok;
}

bool test_rebuilt_node_contributes_no_stale_segment() {
    Fixture fixture;
    (void)fixture.bridge.select_all(fixture.bridge.user, fixture.root, 0);
    StaticSelectionSnapshot before;
    bool ok = expect(fixture.describe(before) && before.count == 2, "two segments before rebuild");

    // Replace the second node in place: same id, new construction serial. Its captured segment
    // must vanish rather than describe bytes of a different node.
    std::unique_ptr<Node> removed = fixture.root.remove_child(*fixture.other);
    (void)removed;
    auto replacement = std::make_unique<Node>(fixture.other->id());
    replacement->set_element_kind(ElementKind::Text);
    replacement->set_bounds({0, 40, 300, 24});
    replacement->set_paint_data(text_payload("second label"));
    fixture.root.add_child(std::move(replacement));

    StaticSelectionSnapshot after;
    ok = expect(fixture.describe(after), "the remaining segment is describable") && ok;
    ok = expect(after.count == 1, "the rebuilt node's segment is dropped") && ok;
    ok = expect(after.segments[0].node == fixture.label->id(), "the live node stays") && ok;
    return ok;
}

bool test_set_selection_installs_clamps_and_refuses() {
    Fixture fixture;
    std::uint64_t before = tessera::ui::static_selection_epoch(fixture.bridge);
    auto installed =
        fixture.bridge.set_selection(fixture.bridge.user, fixture.root, fixture.label->id(), 3, 8);
    bool ok =
        expect(installed.node == fixture.label->id() && installed.begin == 3 && installed.end == 8,
               "the requested byte range is installed");
    ok = expect(tessera::ui::static_selection_epoch(fixture.bridge) != before,
                "installing advances the selection revision") &&
         ok;
    StaticSelectionSnapshot snapshot;
    ok = expect(fixture.describe(snapshot) && snapshot.count == 1,
                "the installed range describes") &&
         ok;
    ok = expect(snapshot.segments[0].begin == 3 && snapshot.segments[0].end == 8,
                "describe sees the installed range") &&
         ok;
    ok = expect(snapshot.has_caret && snapshot.caret == 8, "and the caret") && ok;

    // Past the end clamps to the text length (17 bytes).
    auto clamped = fixture.bridge.set_selection(fixture.bridge.user, fixture.root,
                                                fixture.label->id(), 5, 999);
    ok = expect(clamped.begin == 5 && clamped.end == 17, "an over-long range clamps") && ok;

    // A non-candidate node is refused: the selection is dropped, not invented.
    fixture.other->set_user_select(UserSelect::None);
    auto refused =
        fixture.bridge.set_selection(fixture.bridge.user, fixture.root, fixture.other->id(), 0, 4);
    ok = expect(refused.node == 0, "selecting a user-select:none node is refused") && ok;
    StaticSelectionSnapshot refused_snapshot;
    ok = expect(fixture.describe(refused_snapshot) && refused_snapshot.count == 0,
                "and no selection remains") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = test_click_caret_is_described() && ok;
    ok = test_drag_segment_is_described() && ok;
    ok = test_select_all_reports_one_segment_per_node() && ok;
    ok = test_rebuilt_node_contributes_no_stale_segment() && ok;
    ok = test_set_selection_installs_clamps_and_refuses() && ok;
    if (!ok) {
        return 1;
    }
    std::cout << "static_selection_accessible: ok\n";
    return 0;
}
