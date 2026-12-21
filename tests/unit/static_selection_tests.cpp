// SPDX-License-Identifier: MIT
//
// Static-text selection through the real router (issue #1326 slice 2): timestamped InputEvents
// drive press/drag/release and the copy chord; the bridge (real controller, real paint geometry,
// MemoryClipboard) does the rest. Deterministic stub metrics throughout - no wall clock, no
// system fonts. The x-for-offset search follows selection_controller_tests: it finds the point
// whose hit lands on a byte instead of assuming an advance.

#include "static_selection_bridge.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace {

namespace key = tessera::ui::key;
using tessera::ui::ElementKind;
using tessera::ui::Event;
using tessera::ui::EventType;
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
using tessera::ui::UserSelect;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;
using tessera::ui::text::EditController;
using tessera::ui::text::TextInputRuntime;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "static_selection: " << message << "\n";
    }
    return condition;
}

// A per-node computed-style stub, the same shape the paint-decoration tests use.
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

ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle style;
    for (const auto& [property, value] : values) {
        style.set(property, value);
    }
    return style;
}

PaintData text_payload(std::string_view text) {
    PaintData data;
    data.kind = PaintKind::Text;
    data.text.assign(text);
    return data;
}

// The editable half of the precedence test: a focused field that consumes its own Ctrl+C through
// the real runtime, exactly as a generated field does.
struct FieldNode final : Node {
    using Node::Node;
    TextInputRuntime* runtime = nullptr;

    void on_event(Event& event) override {
        if (runtime != nullptr) {
            (void)runtime->handle_event(event);
        }
    }
};

struct Fixture {
    Node root{1};
    Node* label = nullptr;      // id 2: "hello brave world"
    Node* other = nullptr;      // id 3: a second label, press target for "elsewhere"
    Node* none_label = nullptr; // id 4: user-select none
    Node* spanned = nullptr;    // id 5: spanned paragraph (gated)
    Node* centered = nullptr;   // id 6: centered "abcde"
    FieldNode* field = nullptr; // id 7: editable TextInput

    StubStyles styles;
    // The bridge reads its provider through this slot (the factory's contract since the
    // dangling-provider fix): a stable address whose value the fixture sets once.
    StyleProvider* styles_slot = &styles;
    // The metrics slot (slice T4): null is the deterministic stub, exactly the pre-T4 behaviour
    // these fixtures pin. `static_selection_metrics_tests` drives a lent source through the
    // same slot shape.
    const tessera::ui::paint::PaintTextMetricsSource* metrics_slot = nullptr;
    tessera::hal::MemoryClipboard clipboard;
    EditController edit;
    TextInputRuntime runtime{edit};
    StaticSelectionBridge bridge{};
    InputRouter router;
    // The pointer the fixture presses with. The platforms deliver the mouse as pointer 0 (Win32,
    // web), so the gesture tests also run with it: 0 must not read as "no gesture".
    std::uint32_t pointer_id = 1;

    explicit Fixture(bool with_field = false) {
        root.set_bounds({0, 0, 400, 200});
        label = add_text(2, {0, 0, 300, 24}, "hello brave world");
        other = add_text(3, {0, 40, 300, 24}, "second label");
        none_label = add_text(4, {0, 80, 300, 24}, "untouchable");
        none_label->set_user_select(UserSelect::None);
        spanned = add_text(5, {0, 120, 300, 24}, "spanned text here");
        {
            PaintData data = text_payload("spanned text here");
            data.spans_mut().push_back(tessera::ui::PaintSpan{50, 0, 7});
            data.spans_mut().push_back(tessera::ui::PaintSpan{51, 8, 12});
            spanned->set_paint_data(std::move(data));
        }
        centered = add_text(6, {0, 160, 200, 24}, "abcde");
        styles.set(6, styled({{"text-align", "center"}, {"font-size", "16px"}}));
        styles.set(2, styled({{"font-size", "16px"}}));
        styles.set(3, styled({{"font-size", "16px"}}));
        styles.set(4, styled({{"font-size", "16px"}}));
        styles.set(5, styled({{"font-size", "16px"}}));

        if (with_field) {
            auto owner = std::make_unique<FieldNode>(7);
            field = owner.get();
            field->runtime = &runtime;
            field->set_element_kind(ElementKind::TextInput);
            field->set_bounds({0, 190, 200, 24});
            field->set_focusable(true);
            field->set_paint_data(text_payload("field text"));
            root.add_child(std::move(owner));
            edit.set_text("field text");
            edit.set_clipboard(&clipboard);
            runtime.attach(field);
            styles.set(7, styled({{"font-size", "16px"}}));
        }

        bridge = tessera::ui::make_static_selection_bridge(&styles_slot, &metrics_slot, &clipboard);
        router.set_static_selection_bridge(bridge);
    }
    ~Fixture() {
        router.set_static_selection_bridge({});
        tessera::ui::destroy_static_selection_bridge(bridge);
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

    // World x whose press caret lands on `offset` in `node`'s text, by search through the real
    // router: press at mid, read the published caret (a collapsed selection's decoration caret),
    // refine. The settled range after a press is the caret, so the decoration carries it.
    float x_for_offset(Node& node, std::size_t offset, float y) {
        // Bisect on the caret offset: the bisection converges on the left edge of the interval
        // that maps to it, and one pixel inside that edge is safely past the tie-break. Each
        // probe press is 1 s after the last,
        // outside the 0.5 s double-click window, so every probe is a streak-1 caret press.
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
        return high + 1.0f;
    }

    void press(float x, float y, double t = 1.0) {
        InputEvent event;
        event.type = InputEventType::PointerDown;
        event.x = x;
        event.y = y;
        event.pointer_id = pointer_id;
        event.button = PointerButton::Left;
        event.is_primary = true;
        event.timestamp_s = t;
        (void)router.dispatch(root, event);
    }
    void move(float x, float y, double t = 1.1) {
        InputEvent event;
        event.type = InputEventType::PointerMove;
        event.x = x;
        event.y = y;
        event.pointer_id = pointer_id;
        event.button = PointerButton::Left;
        event.is_primary = true;
        event.timestamp_s = t;
        (void)router.dispatch(root, event);
    }
    void release(float x, float y, double t = 1.2) {
        InputEvent event;
        event.type = InputEventType::PointerUp;
        event.x = x;
        event.y = y;
        event.pointer_id = pointer_id;
        event.button = PointerButton::Left;
        event.is_primary = true;
        event.timestamp_s = t;
        (void)router.dispatch(root, event);
    }
    void key_down(std::uint32_t code, Modifier modifiers, double t = 2.0) {
        InputEvent event;
        event.type = InputEventType::KeyDown;
        event.key = code;
        event.modifiers = modifiers;
        event.is_primary = true;
        event.timestamp_s = t;
        (void)router.dispatch(root, event);
    }
    void copy_chord(double t = 2.0) {
        key_down('C', Modifier::Control, t);
    }

    [[nodiscard]] std::string decoration_of(const Node& node) const {
        if (const auto& data = node.paint_data(); data && data->decoration()) {
            const auto& dec = *data->decoration();
            return std::to_string(dec.selection_begin) + ":" + std::to_string(dec.selection_end) +
                   "@" + std::to_string(dec.caret_byte_offset);
        }
        return "none";
    }
};

// Single click + drag selects the dragged range; the decoration is published; a later press
// elsewhere clears it and selects there instead.
bool test_drag_selects_and_publishes(std::uint32_t pointer_id) {
    Fixture fixture;
    fixture.pointer_id = pointer_id;
    const float x0 = fixture.x_for_offset(*fixture.label, 0, 12.0f);
    const float x5 = fixture.x_for_offset(*fixture.label, 5, 12.0f);
    fixture.press(x0, 12.0f, 10.0);
    fixture.move(x5, 12.0f, 10.1);
    fixture.release(x5, 12.0f, 10.2);
    bool ok = expect(fixture.router.static_selection().readable() &&
                         fixture.router.static_selection().node == fixture.label->id(),
                     "a drag settles a readable range on the label");
    ok = expect(fixture.clipboard.text().empty(), "nothing copied yet") && ok;
    const auto& data = fixture.label->paint_data();
    ok = expect(data.has_value() && data->decoration().has_value() &&
                    data->decoration()->selection_begin == 0 &&
                    data->decoration()->selection_end == 5,
                "the decoration publishes bytes 0..5") &&
         ok;

    // A press elsewhere (the second label) replaces the selection and clears the first node.
    const float ox = fixture.x_for_offset(*fixture.other, 0, 52.0f);
    fixture.press(ox, 52.0f, 20.0);
    fixture.release(ox, 52.0f, 20.1);
    ok = expect(!fixture.label->paint_data()->decoration().has_value(),
                "the first node's decoration clears on the next press elsewhere") &&
         ok;
    return ok;
}

// Double-click selects the word on the second PointerDown (before release); triple-click the
// paragraph. Both go through the real router, proving the streak peek wiring.
bool test_double_and_triple_click(std::uint32_t pointer_id) {
    Fixture fixture;
    fixture.pointer_id = pointer_id;
    const float x_brave = fixture.x_for_offset(*fixture.label, 7, 12.0f); // inside "brave"
    fixture.press(x_brave, 12.0f, 30.0);
    fixture.release(x_brave, 12.0f, 30.05);
    bool ok = expect(!fixture.router.static_selection().readable(),
                     "a single click is a collapsed caret, not a range");
    // Second press inside the window: the word is selected before the release.
    fixture.press(x_brave, 12.0f, 30.2);
    ok = expect(fixture.router.static_selection().readable(),
                "the second PointerDown already selects (peek wiring)") &&
         ok;
    {
        const auto& data = fixture.label->paint_data();
        ok = expect(data.has_value() && data->decoration().has_value() &&
                        data->decoration()->selection_begin == 6 &&
                        data->decoration()->selection_end == 11,
                    "the word 'brave' (bytes 6..11) is published on the press") &&
             ok;
    }
    fixture.release(x_brave, 12.0f, 30.25);
    // Third press: the paragraph (the whole line here, no LF in the fixture text).
    fixture.press(x_brave, 12.0f, 30.4);
    ok = expect(fixture.router.static_selection().readable() &&
                    fixture.router.static_selection().begin == 0 &&
                    fixture.router.static_selection().end == 17,
                "the third PointerDown selects the paragraph") &&
         ok;
    fixture.release(x_brave, 12.0f, 30.45);

    // Double-click a word, then click empty space: the selection and both of its handles go.
    fixture.press(x_brave, 12.0f, 40.0);
    fixture.release(x_brave, 12.0f, 40.05);
    fixture.press(x_brave, 12.0f, 40.2);
    fixture.release(x_brave, 12.0f, 40.25);
    ok = expect(fixture.decoration_of(*fixture.label) == "6:11@11", "the double-click settles") &&
         ok;
    fixture.press(380.0f, 190.0f, 41.0);
    fixture.release(380.0f, 190.0f, 41.05);
    ok = expect(!fixture.router.static_selection().readable() &&
                    !fixture.label->paint_data()->decoration().has_value(),
                "a click on empty space clears the selection and its handles") &&
         ok;
    return ok;
}

// Ctrl+C writes the selected substr; an unreadable range touches nothing.
bool test_copy_chord() {
    Fixture fixture;
    const float x0 = fixture.x_for_offset(*fixture.label, 6, 12.0f);
    const float x5 = fixture.x_for_offset(*fixture.label, 11, 12.0f);
    fixture.press(x0, 12.0f, 40.0);
    fixture.move(x5, 12.0f, 40.1);
    fixture.release(x5, 12.0f, 40.2);
    fixture.copy_chord(41.0);
    bool ok = expect(fixture.clipboard.text() == "brave", "Ctrl+C copies the selected word bytes");
    // Collapse the selection (a fresh single press), then copy again: nothing written.
    const float xc = fixture.x_for_offset(*fixture.label, 1, 12.0f);
    fixture.press(xc, 12.0f, 50.0);
    fixture.release(xc, 12.0f, 50.1);
    (void)fixture.clipboard.write_text("sentinel");
    fixture.copy_chord(51.0);
    ok = expect(fixture.clipboard.text() == "sentinel",
                "an unreadable range leaves the clipboard untouched") &&
         ok;
    // Cmd+C (Meta, no Control) copies too; Ctrl+Meta+C does not (the app's chord).
    const float xa = fixture.x_for_offset(*fixture.label, 0, 12.0f);
    const float xb = fixture.x_for_offset(*fixture.label, 5, 12.0f);
    fixture.press(xa, 12.0f, 60.0);
    fixture.move(xb, 12.0f, 60.1);
    fixture.release(xb, 12.0f, 60.2);
    fixture.key_down('C', Modifier::Meta, 61.0);
    ok = expect(fixture.clipboard.text() == "hello", "Meta+C copies like Ctrl+C") && ok;
    fixture.key_down('C', Modifier::Control | Modifier::Meta, 62.0);
    ok = expect(fixture.clipboard.text() == "hello",
                "Ctrl+Meta+C writes nothing (no second copy happened)") &&
         ok;
    return ok;
}

// An editable field keeps its own Ctrl+C: with the field focused, the static range is not
// copied - the field's selection is.
bool test_editable_priority() {
    Fixture fixture(true);
    // Select static text first.
    const float x0 = fixture.x_for_offset(*fixture.label, 0, 12.0f);
    const float x5 = fixture.x_for_offset(*fixture.label, 5, 12.0f);
    fixture.press(x0, 12.0f, 70.0);
    fixture.move(x5, 12.0f, 70.1);
    fixture.release(x5, 12.0f, 70.2);
    bool ok = expect(fixture.router.static_selection().readable(),
                     "the static range is settled before focus moves");
    // Focus the field and give it its own selection ("field").
    fixture.press(10.0f, 200.0f, 71.0);
    fixture.release(10.0f, 200.0f, 71.05);
    fixture.edit.select_all();
    fixture.runtime.publish_decoration();
    (void)fixture.clipboard.write_text("sentinel");
    fixture.copy_chord(72.0);
    // The field consumed Ctrl+C itself (its runtime handled the key), so the router's static
    // copy never ran: the clipboard holds the field's text, and the static range is untouched.
    ok = expect(fixture.clipboard.text() == "field text",
                "the focused editable's Ctrl+C wins over the static copy") &&
         ok;
    // Pressing the field already replaced the static selection (a press elsewhere clears it),
    // so the settled range reads none - and crucially the field's copy, not a static one, ran.
    ok = expect(fixture.router.static_selection().node == 0,
                "the field press replaced the static selection") &&
         ok;
    return ok;
}

// user-select: none never starts a selection and publishes nothing.
bool test_user_select_none() {
    Fixture fixture;
    fixture.press(10.0f, 92.0f, 80.0);
    fixture.move(60.0f, 92.0f, 80.1);
    fixture.release(60.0f, 92.0f, 80.2);
    bool ok = expect(fixture.router.static_selection().node == 0, "none starts no selection");
    ok = expect(!fixture.none_label->paint_data()->decoration().has_value(),
                "and publishes no decoration");
    fixture.copy_chord(81.0);
    ok = expect(fixture.clipboard.text().empty(), "nor does it copy");
    return ok;
}

// Centered text: the shared paint geometry puts the run in the middle of the box, and the hit
// must land on the glyph actually painted there (the survey's coordinate trap).
bool test_centered_geometry() {
    Fixture fixture;
    // "abcde" is 5 stub glyphs; centred in a 200px box it starts at (200 - width)/2. A press at
    // x=0 (box edge) must land on the first glyph's left edge (offset 0), and a press well
    // inside the first glyph must still be offset 0 or 1 - never a mid-text caret that a
    // start-aligned derivation would produce.
    const float x_first = fixture.x_for_offset(*fixture.centered, 0, 172.0f);
    fixture.press(x_first, 172.0f, 90.0);
    fixture.release(x_first, 172.0f, 90.05);
    bool ok = expect(fixture.label->id() != fixture.centered->id(), "fixture sanity");
    const auto& settled = fixture.router.static_selection();
    ok = expect(settled.node == fixture.centered->id(), "the press settled on the centered node") &&
         ok;
    // Drag to the last glyph and copy: the copied bytes are the whole centered run, proving the
    // offsets came from the painted (centered) geometry, not the box origin.
    const float x_last = fixture.x_for_offset(*fixture.centered, 5, 172.0f);
    fixture.press(x_first, 172.0f, 91.0);
    fixture.move(x_last, 172.0f, 91.1);
    fixture.release(x_last, 172.0f, 91.2);
    fixture.copy_chord(92.0);
    ok = expect(fixture.clipboard.text() == "abcde",
                "centered text copies the glyphs under the points") &&
         ok;
    return ok;
}

// Spanned text is gated: a press starts nothing and no decoration is published, so span styling
// survives (paint would route a decorated spanned node away from paint_spanned_text).
bool test_spanned_gated() {
    Fixture fixture;
    fixture.press(10.0f, 132.0f, 100.0);
    fixture.move(80.0f, 132.0f, 100.1);
    fixture.release(80.0f, 132.0f, 100.2);
    bool ok = expect(fixture.router.static_selection().node == 0,
                     "a spanned node starts no static selection");
    ok = expect(!fixture.spanned->paint_data()->decoration().has_value(),
                "and carries no decoration that would strip its spans");
    fixture.copy_chord(101.0);
    ok = expect(fixture.clipboard.text().empty(), "nor does it copy");
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    for (const std::uint32_t pointer_id : {1U, 0U}) {
        ok = test_drag_selects_and_publishes(pointer_id) && ok;
        ok = test_double_and_triple_click(pointer_id) && ok;
    }
    ok = test_copy_chord() && ok;
    ok = test_editable_priority() && ok;
    ok = test_user_select_none() && ok;
    ok = test_centered_geometry() && ok;
    ok = test_spanned_gated() && ok;
    if (!ok) {
        tessera::testing::err() << "static_selection: failed\n";
        return 1;
    }
    tessera::testing::out() << "static_selection: ok\n";
    return 0;
}
