// SPDX-License-Identifier: MIT
//
// Cross-node drag, paint fan-out and the extent copy join (issue #1326 slice 3c): a press
// dragged into a different snapshot entry installs the extent form, every covered node
// paints its segment, and copying assembles the joined text. Driven through the real
// router + bridge (same harness shape as static_selection_tests); deterministic stub
// metrics throughout - no wall clock, no system fonts.
//
// The x-for-offset helper follows slice 2's: it bisects on the published caret so the
// point that lands on a byte offset is found through the real geometry, never assumed.

#include "static_selection_bridge.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/static_selection.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace {

using tessera::rendering::rhi::Rect;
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
using tessera::ui::UserSelect;
using tessera::ui::detail::ExtentProbe;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;
using tessera::ui::text::EditController;
using tessera::ui::text::TextInputRuntime;

const char* g_current_test = "?";
bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "static_selection_cross_node [" << g_current_test
                                << "]: " << message << "\n";
    }
    return condition;
}

// A per-node computed-style stub, the same shape the slice-2/3b tests use.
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

struct Fixture {
    Node root{1};
    StubStyles styles;
    StyleProvider* styles_slot = &styles;
    tessera::hal::MemoryClipboard clipboard;
    // Owned by the fixture so the bridge's metrics slot stays valid for its lifetime.
    EditController edit;
    TextInputRuntime runtime{edit};
    StaticSelectionBridge bridge{};
    InputRouter router;

    Fixture() {
        root.set_bounds({0, 0, 400, 400});
        bridge = tessera::ui::make_static_selection_bridge(&styles_slot, nullptr, &clipboard);
        router.set_static_selection_bridge(bridge);
    }
    ~Fixture() {
        router.set_static_selection_bridge({});
        tessera::ui::destroy_static_selection_bridge(bridge);
    }

    Node* add_box(Node& parent, NodeId id, Rect bounds) {
        auto owner = std::make_unique<Node>(id);
        Node* node = owner.get();
        node->set_bounds(bounds);
        parent.add_child(std::move(owner));
        return node;
    }
    Node* add_text(Node& parent, NodeId id, Rect bounds, std::string_view text,
                   UserSelect policy = UserSelect::Auto) {
        auto owner = std::make_unique<Node>(id);
        Node* node = owner.get();
        node->set_element_kind(ElementKind::Text);
        node->set_bounds(bounds);
        node->set_paint_data(text_payload(text));
        node->set_user_select(policy);
        parent.add_child(std::move(owner));
        styles.set(id, styled({{"font-size", "16px"}}));
        return node;
    }

    void press(float x, float y, double t) {
        InputEvent event;
        event.type = InputEventType::PointerDown;
        event.x = x;
        event.y = y;
        event.pointer_id = 1;
        event.button = PointerButton::Left;
        event.is_primary = true;
        event.timestamp_s = t;
        (void)router.dispatch(root, event);
    }
    void move(float x, float y, double t) {
        InputEvent event;
        event.type = InputEventType::PointerMove;
        event.x = x;
        event.y = y;
        event.pointer_id = 1;
        event.button = PointerButton::Left;
        event.is_primary = true;
        event.timestamp_s = t;
        (void)router.dispatch(root, event);
    }
    void release(float x, float y, double t) {
        InputEvent event;
        event.type = InputEventType::PointerUp;
        event.x = x;
        event.y = y;
        event.pointer_id = 1;
        event.button = PointerButton::Left;
        event.is_primary = true;
        event.timestamp_s = t;
        (void)router.dispatch(root, event);
    }
    void key_down(std::uint32_t code, Modifier modifiers, double t) {
        InputEvent event;
        event.type = InputEventType::KeyDown;
        event.key = code;
        event.modifiers = modifiers;
        event.is_primary = true;
        event.timestamp_s = t;
        (void)router.dispatch(root, event);
    }
    void copy_chord(double t) {
        key_down('C', Modifier::Control, t);
    }
    void select_all_chord(double t) {
        key_down('A', Modifier::Control, t);
    }

    // World x whose press caret lands on `offset` in `node`'s text, by bisection through the
    // real router (slice 2's search): probe presses sit 1 s apart, outside the double-click
    // window, so every probe is a streak-1 caret press.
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
        // Keep the probe point inside the node's own box: the bisection's edge can sit a
        // pixel past the box's right edge, where `hit_test_deep` names the wrapper instead
        // of the row (slice 3c's drag resolves the deepest candidate under the hit, but
        // the probe itself should land on the row like a real pointer over its text).
        // `low` above has bisected to the caret threshold, not the box left edge: clamp
        // against the box's own extent (captured before the loop moved `low`).
        const float box_left = node.world_bounds().x;
        const float box_right = box_left + std::max(0.0f, node.world_bounds().width);
        const float inside = std::min(high + 1.0f, box_right - 1.0f);
        return std::max(inside, box_left);
    }

    [[nodiscard]] ExtentProbe extent_probe() const {
        return tessera::ui::detail::extent_probe_for_test(bridge);
    }

    [[nodiscard]] static bool decorated(const Node& node, std::size_t& begin, std::size_t& end) {
        const auto& data = node.paint_data();
        if (!data || !data->decoration()) {
            return false;
        }
        begin = data->decoration()->selection_begin;
        end = data->decoration()->selection_end;
        return true;
    }
};

// Press in A, drag into B: the extent installs, both nodes paint their segments, release
// persists it, and copying joins the two segments with one newline between blocks.
bool test_cross_node_drag_and_join() {
    g_current_test = "test_cross_node_drag_and_join";
    Fixture fixture;
    Node* block_a = fixture.add_box(fixture.root, 10, {0, 0, 400, 60});
    fixture.styles.set(10, styled({{"display", "block"}}));
    Node* alpha = fixture.add_text(*block_a, 11, {0, 0, 300, 24}, "alpha alpha");
    Node* block_b = fixture.add_box(fixture.root, 12, {0, 80, 400, 60});
    fixture.styles.set(12, styled({{"display", "block"}}));
    Node* bravo = fixture.add_text(*block_b, 13, {0, 0, 300, 24}, "bravo bravo");

    const float xa = fixture.x_for_offset(*alpha, 6, 12.0f); // press anchor inside "alpha alpha"
    const float xb = fixture.x_for_offset(*bravo, 5, 92.0f); // end of "bravo"
    fixture.press(xa, 12.0f, 10.0);
    fixture.move(xb, 92.0f, 10.1);
    bool ok = expect(fixture.router.static_selection().extent,
                     "dragging into another entry installs the extent form");
    const auto& settled = fixture.router.static_selection();
    ok = expect(settled.node == alpha->id() && settled.begin == 6 && settled.scope_first == 0 &&
                    settled.scope_last == 1 && settled.end == 5,
                "the extent names the first entry at the press offset and the last at the drag "
                "offset") &&
         ok;
    std::size_t begin = 0;
    std::size_t end = 0;
    ok = expect(Fixture::decorated(*alpha, begin, end) && begin == 6 && end == 11,
                "fan-out paints the first node's segment from the anchor") &&
         ok;
    ok = expect(Fixture::decorated(*bravo, begin, end) && begin == 0 && end == 5,
                "fan-out paints the last node's head segment") &&
         ok;
    fixture.release(xb, 92.0f, 10.2);
    ok = expect(fixture.router.static_selection().readable() &&
                    fixture.router.static_selection().extent,
                "release persists the extent") &&
         ok;
    fixture.copy_chord(11.0);
    ok = expect(fixture.clipboard.text() == "alpha\nbravo",
                "the extent copy joins the dragged segments with one newline between blocks") &&
         ok;
    // The next press resets to the single-node flow and clears both decorations.
    fixture.press(fixture.x_for_offset(*alpha, 0, 12.0f), 12.0f, 20.0);
    ok = expect(!fixture.router.static_selection().extent, "a fresh press resets to single-node") &&
         ok;
    ok = expect(!bravo->paint_data()->decoration().has_value(),
                "the fan-out decoration clears on the next press") &&
         ok;
    fixture.release(0.0f, 12.0f, 20.1);
    return ok;
}

// Dragging backwards across the anchor (press in B, drag up into A) normalizes: the extent
// reads in document order regardless of travel direction, and copies A..B.
bool test_backward_drag_normalizes() {
    g_current_test = "test_backward_drag_normalizes";
    Fixture fixture;
    Node* block_a = fixture.add_box(fixture.root, 10, {0, 0, 400, 60});
    fixture.styles.set(10, styled({{"display", "block"}}));
    Node* alpha = fixture.add_text(*block_a, 11, {0, 0, 300, 24}, "alpha");
    Node* block_b = fixture.add_box(fixture.root, 12, {0, 80, 400, 60});
    fixture.styles.set(12, styled({{"display", "block"}}));
    Node* bravo = fixture.add_text(*block_b, 13, {0, 0, 300, 24}, "bravo bravo");

    const float xb = fixture.x_for_offset(*bravo, 6, 92.0f); // press anchor in B
    const float xa = fixture.x_for_offset(*alpha, 2, 12.0f); // drag back into A
    fixture.press(xb, 92.0f, 10.0);
    fixture.move(xa, 12.0f, 10.1);
    bool ok = expect(fixture.router.static_selection().extent, "backward cross-node drag installs");
    const auto& settled = fixture.router.static_selection();
    ok = expect(settled.node == alpha->id() && settled.begin == 2 && settled.end == 6 &&
                    settled.scope_first == 0 && settled.scope_last == 1,
                "backward drag normalizes to document order") &&
         ok;
    fixture.release(xa, 12.0f, 10.2);
    fixture.copy_chord(11.0);
    ok = expect(fixture.clipboard.text() == "pha\nbravo",
                "backward extent copies in document order") &&
         ok;
    return ok;
}

// A drag onto a node absent from the press-time snapshot (spawned mid-gesture) is ignored:
// the gesture keeps its last valid endpoint.
bool test_absent_drag_target_ignored() {
    g_current_test = "test_absent_drag_target_ignored";
    Fixture fixture;
    Node* alpha = fixture.add_text(fixture.root, 11, {0, 0, 300, 24}, "alpha");
    Node* bravo = fixture.add_text(fixture.root, 12, {0, 40, 300, 24}, "bravo bravo");

    const float xa = fixture.x_for_offset(*alpha, 0, 12.0f);
    const float xb = fixture.x_for_offset(*bravo, 5, 52.0f);
    fixture.press(xa, 12.0f, 10.0);
    fixture.move(xb, 52.0f, 10.1);
    bool ok = expect(fixture.router.static_selection().extent, "the A..B extent installs first");
    // Spawn a new text node between the rows, then drag onto it: no snapshot entry, ignored.
    Node* spawned = fixture.add_text(fixture.root, 13, {0, 80, 300, 24}, "spawned text");
    // A raw point inside the spawned row (no search presses: those would re-capture).
    const float xs = 20.0f;
    fixture.move(xs, 92.0f, 10.2);
    const auto& settled = fixture.router.static_selection();
    ok = expect(settled.extent && settled.node == alpha->id() && settled.end == 5 &&
                    settled.scope_last == 1,
                "dragging onto a node absent from the snapshot keeps the last valid endpoint") &&
         ok;
    ok = expect(!spawned->paint_data()->decoration().has_value(),
                "the absent node paints no decoration") &&
         ok;
    fixture.release(xs, 92.0f, 10.3);
    return ok;
}

// The fan-out gate: a move that leaves the extent tuple unchanged republishes nothing; a
// move that changes it republishes once. Pinned through the bridge's publish counter.
bool test_drag_publish_gating() {
    g_current_test = "test_drag_publish_gating";
    Fixture fixture;
    Node* alpha = fixture.add_text(fixture.root, 11, {0, 0, 300, 24}, "alpha alpha");
    Node* bravo = fixture.add_text(fixture.root, 12, {0, 40, 300, 24}, "bravo bravo");

    const float xa = fixture.x_for_offset(*alpha, 0, 12.0f);
    const float xb = fixture.x_for_offset(*bravo, 5, 52.0f);
    fixture.press(xa, 12.0f, 10.0);
    (void)fixture.extent_probe();
    fixture.move(xb, 52.0f, 10.1);
    const ExtentProbe after_first = fixture.extent_probe();
    bool ok = expect(fixture.router.static_selection().extent, "extent installs on first move");
    ok = expect(after_first.publish_count >= 1, "the first cross-node move published") && ok;
    // Same endpoint again: no republish.
    fixture.move(xb, 52.0f, 10.2);
    const ExtentProbe after_repeat = fixture.extent_probe();
    ok = expect(after_repeat.publish_count == after_first.publish_count,
                "an unchanged endpoint does not republish") &&
         ok;
    std::size_t begin = 0;
    std::size_t end = 0;
    ok = expect(Fixture::decorated(*alpha, begin, end) && begin == 0 && end == 11,
                "the settled first-node decoration stands") &&
         ok;
    ok = expect(Fixture::decorated(*bravo, begin, end) && begin == 0 && end == 5,
                "the settled last-node decoration stands") &&
         ok;
    fixture.release(xb, 52.0f, 10.3);
    return ok;
}

// Shrinking an installed extent by dragging back clears the decoration of the node that
// falls out of the extent (fan-out clear on the previous covered set).
bool test_shrink_clears_fallen_node() {
    g_current_test = "test_shrink_clears_fallen_node";
    Fixture fixture;
    Node* alpha = fixture.add_text(fixture.root, 11, {0, 0, 300, 24}, "alpha");
    Node* bravo = fixture.add_text(fixture.root, 12, {0, 40, 300, 24}, "bravo");
    Node* charlie = fixture.add_text(fixture.root, 13, {0, 80, 300, 24}, "charlie");

    const float xa = fixture.x_for_offset(*alpha, 0, 12.0f);
    const float xc = fixture.x_for_offset(*charlie, 3, 92.0f);
    const float xb = fixture.x_for_offset(*bravo, 2, 52.0f);
    fixture.press(xa, 12.0f, 10.0);
    fixture.move(xc, 92.0f, 10.1);
    bool ok = expect(fixture.router.static_selection().scope_last == 2 &&
                         fixture.router.static_selection().extent,
                     "the drag covers all three entries");
    std::size_t begin = 0;
    std::size_t end = 0;
    ok = expect(Fixture::decorated(*bravo, begin, end) && begin == 0 && end == 5,
                "the middle node paints its whole text") &&
         ok;
    // Drag back into B: C falls out of the extent and its decoration clears.
    fixture.move(xb, 52.0f, 10.2);
    ok = expect(fixture.router.static_selection().scope_last == 1, "the shrunk extent ends at B") &&
         ok;
    ok = expect(!charlie->paint_data()->decoration().has_value(),
                "the node that fell out of the extent clears its decoration") &&
         ok;
    ok = expect(Fixture::decorated(*bravo, begin, end) && begin == 0 && end == 2,
                "B now paints only its head segment") &&
         ok;
    fixture.release(xb, 52.0f, 10.3);
    fixture.copy_chord(11.0);
    ok = expect(fixture.clipboard.text() == "alphabr", "the shrunk extent copies A..B") && ok;
    return ok;
}

// Copy-join trimming: in the collapse mode (the initial white-space) ASCII whitespace at
// segment edges trims; in `pre` it is preserved. Interior whitespace is untouched either way.
bool test_copy_edge_trimming() {
    g_current_test = "test_copy_edge_trimming";
    Fixture fixture;
    Node* padded = fixture.add_text(fixture.root, 11, {0, 0, 300, 24}, "  padded  text  ");
    Node* second = fixture.add_text(fixture.root, 12, {0, 40, 300, 24}, "  second  ");
    fixture.select_all_chord(2.0);
    bool ok = expect(fixture.router.static_selection().extent, "extent installed");
    fixture.copy_chord(3.0);
    // No block containers here, so the segments concatenate; each trims its edges.
    ok = expect(fixture.clipboard.text() == "padded  textsecond",
                "collapse mode trims segment edges, interior whitespace untouched") &&
         ok;

    Fixture pre_fixture;
    Node* pre_text =
        pre_fixture.add_text(pre_fixture.root, 11, {0, 0, 300, 24}, "  padded  text  ");
    pre_fixture.styles.set(11, styled({{"font-size", "16px"}, {"white-space", "pre"}}));
    Node* pre_second = pre_fixture.add_text(pre_fixture.root, 12, {0, 40, 300, 24}, "  second  ");
    pre_fixture.styles.set(12, styled({{"font-size", "16px"}, {"white-space", "pre"}}));
    (void)padded;
    (void)second;
    (void)pre_text;
    (void)pre_second;
    pre_fixture.select_all_chord(2.0);
    pre_fixture.copy_chord(3.0);
    ok = expect(pre_fixture.clipboard.text() == "  padded  text  "
                                                "  second  ",
                "pre mode preserves segment edges") &&
         ok;
    return ok;
}

// An oversize extent copy fails whole: the joined payload would exceed the clipboard's
// 64 KiB bound, so nothing writes and the selection stands (never a truncation).
bool test_oversize_extent_copy_refused() {
    g_current_test = "test_oversize_extent_copy_refused";
    Fixture fixture;
    // PaintData caps one node's text at 4096 bytes (kMaxTextBytes), so an oversize extent
    // is assembled from many nodes: 17 rows of 4096 bytes join to 69632 > the clipboard's
    // 64 KiB bound. The whole copy must refuse (clipboard untouched, selection stands).
    const std::string row(4096, 'x');
    for (NodeId id = 11; id < 28; ++id) {
        fixture.add_text(fixture.root, id, {0, static_cast<float>((id - 11) * 30), 300, 24}, row);
    }
    fixture.select_all_chord(2.0);
    bool ok = expect(fixture.router.static_selection().extent &&
                         fixture.router.static_selection().readable(),
                     "the oversize extent installs and reads readable");
    (void)fixture.clipboard.write_text("sentinel");
    fixture.copy_chord(3.0);
    ok = expect(fixture.clipboard.text() == "sentinel",
                "an oversize extent copy writes nothing (never truncates)") &&
         ok;
    ok = expect(fixture.router.static_selection().extent,
                "the selection stands after the refused copy") &&
         ok;
    return ok;
}

// A covered node that gains spans mid-gesture: publish refuses its decoration; when the
// gaining node is an endpoint the whole extent drops (the documented posture).
bool test_covered_node_gains_spans() {
    g_current_test = "test_covered_node_gains_spans";
    Fixture fixture;
    Node* alpha = fixture.add_text(fixture.root, 11, {0, 0, 300, 24}, "alpha");
    Node* bravo = fixture.add_text(fixture.root, 12, {0, 40, 300, 24}, "bravo");
    const float xa = fixture.x_for_offset(*alpha, 0, 12.0f);
    const float xb = fixture.x_for_offset(*bravo, 5, 52.0f);
    fixture.press(xa, 12.0f, 10.0);
    fixture.move(xb, 52.0f, 10.1);
    bool ok = expect(fixture.router.static_selection().extent, "extent installs before the gain");
    // Bravo (the last endpoint) gains spans, then the drag moves: publish must drop the
    // extent rather than paint a decoration that would strip the span styling.
    PaintData spanned = text_payload("bravo");
    spanned.spans_mut().push_back(tessera::ui::PaintSpan{50, 0, 5});
    bravo->set_paint_data(std::move(spanned));
    const float xb2 = fixture.x_for_offset(*bravo, 3, 52.0f);
    fixture.move(xb2, 52.0f, 10.2);
    ok = expect(fixture.router.static_selection().node == 0,
                "an endpoint gaining spans drops the whole extent") &&
         ok;
    ok = expect(!alpha->paint_data()->decoration().has_value(),
                "the dropped extent clears the anchor decoration too") &&
         ok;
    fixture.release(xb2, 52.0f, 10.3);
    return ok;
}

// The contain clamp: a press inside a contain scope captures only that scope, so a drag
// outside it cannot extend the extent past the boundary (the absent-target rule applies:
// nodes outside the snapshot are ignored as drag targets).
bool test_contain_clamp_blocks_exit() {
    g_current_test = "test_contain_clamp_blocks_exit";
    Fixture fixture;
    Node* scope = fixture.add_box(fixture.root, 10, {0, 0, 400, 120});
    scope->set_user_select(UserSelect::Contain);
    Node* inside =
        fixture.add_text(*scope, 11, {0, 0, 300, 24}, "inside text", UserSelect::Contain);
    Node* inside2 =
        fixture.add_text(*scope, 12, {0, 40, 300, 24}, "inside two", UserSelect::Contain);
    (void)inside2;
    Node* outside = fixture.add_text(fixture.root, 13, {0, 200, 300, 24}, "outside text");

    const float xi = fixture.x_for_offset(*inside, 0, 12.0f);
    const float xo = fixture.x_for_offset(*outside, 4, 212.0f);
    fixture.press(xi, 12.0f, 10.0);
    fixture.move(xo, 212.0f, 10.1);
    bool ok = expect(fixture.router.static_selection().node == inside->id() &&
                         !fixture.router.static_selection().extent,
                     "a drag out of the contain scope installs no extent (clamped)");
    // A drag within the scope still extends across its entries.
    // A raw point inside the second row (the search helper's presses would re-capture
    // the snapshot mid-gesture and reset the anchor); offset 4 lands past "insi".
    const float xi2 = 30.0f;
    fixture.move(xi2, 52.0f, 10.2);
    ok = expect(fixture.router.static_selection().extent &&
                    fixture.router.static_selection().node == inside->id(),
                "a drag inside the scope extends across its entries") &&
         ok;
    fixture.release(xi2, 52.0f, 10.3);
    fixture.copy_chord(11.0);
    ok = expect(fixture.clipboard.text() == "inside textinsi",
                "the clamped extent copies only scope text") &&
         ok;
    (void)outside;
    return ok;
}

// A drag against a settled Ctrl+A extent updates its endpoints within the same snapshot
// (slice 3c defines what 3b refused): the extent shrinks/extends, fan-out follows.
bool test_drag_against_select_all_extent() {
    g_current_test = "test_drag_against_select_all_extent";
    Fixture fixture;
    Node* alpha = fixture.add_text(fixture.root, 11, {0, 0, 300, 24}, "alpha");
    Node* bravo = fixture.add_text(fixture.root, 12, {0, 40, 300, 24}, "bravo");
    Node* charlie = fixture.add_text(fixture.root, 13, {0, 80, 300, 24}, "charlie");
    fixture.select_all_chord(2.0);
    bool ok = expect(fixture.router.static_selection().extent &&
                         fixture.router.static_selection().scope_last == 2,
                     "Ctrl+A installs the full extent");
    // A press-drag gesture: press in A (resets to single-node per the persistence rule),
    // then drag into B installs the shrunk A..B extent.
    const float xa = fixture.x_for_offset(*alpha, 5, 12.0f);
    const float xb = fixture.x_for_offset(*bravo, 2, 52.0f);
    fixture.press(xa, 12.0f, 10.0);
    fixture.move(xb, 52.0f, 10.1);
    ok = expect(fixture.router.static_selection().extent &&
                    fixture.router.static_selection().scope_last == 1 &&
                    fixture.router.static_selection().end == 2,
                "the press-drag shrinks the settled extent to A..B") &&
         ok;
    std::size_t begin = 0;
    std::size_t end = 0;
    ok = expect(!charlie->paint_data()->decoration().has_value(),
                "C falls out of the shrunk extent and clears") &&
         ok;
    ok = expect(Fixture::decorated(*bravo, begin, end) && begin == 0 && end == 2,
                "B paints its head segment to the drag offset") &&
         ok;
    fixture.release(xb, 52.0f, 10.2);
    (void)charlie;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = test_cross_node_drag_and_join() && ok;
    ok = test_backward_drag_normalizes() && ok;
    ok = test_absent_drag_target_ignored() && ok;
    ok = test_drag_publish_gating() && ok;
    ok = test_shrink_clears_fallen_node() && ok;
    ok = test_copy_edge_trimming() && ok;
    ok = test_oversize_extent_copy_refused() && ok;
    ok = test_covered_node_gains_spans() && ok;
    ok = test_contain_clamp_blocks_exit() && ok;
    ok = test_drag_against_select_all_extent() && ok;
    if (!ok) {
        tessera::testing::err() << "static_selection_cross_node: failed\n";
        return 1;
    }
    tessera::testing::out() << "static_selection_cross_node: ok\n";
    return 0;
}
