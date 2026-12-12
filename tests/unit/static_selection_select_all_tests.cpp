// SPDX-License-Identifier: MIT
//
// Ctrl+A scope selection (issue #1326 slices 3b-3c): `user-select: contain` plumbing end to
// end, the run-top scope-root rule, the select-all chord installed as a snapshot extent,
// and (slice 3c) its paint fan-out + copy join. Driven through the real router + bridge
// (same harness shape as static_selection_tests). Deterministic stub styles throughout -
// no wall clock, no fonts.

#include "static_selection_bridge.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/static_selection.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::rendering::rhi::Rect;
using tessera::ui::ElementKind;
using tessera::ui::Event;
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
using tessera::ui::detail::ScopeProbeEntry;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;
using tessera::ui::text::EditController;
using tessera::ui::text::TextInputRuntime;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "static_selection_select_all: " << message << "\n";
    }
    return condition;
}

// A per-node computed-style stub, the same shape the slice-2/scope tests use.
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

// The editable half of the precedence test: a focused field that consumes its own chords
// through the real runtime, exactly as a generated field does.
struct FieldNode final : Node {
    using Node::Node;
    TextInputRuntime* runtime = nullptr;

    void on_event(Event& event) override {
        if (runtime != nullptr) {
            (void)runtime->handle_event(event);
        }
    }
};

// A focusable box whose handler consumes every key it sees: the gating probe's app side.
struct ConsumingNode final : Node {
    using Node::Node;

    void on_event(Event& event) override {
        if (event.type == tessera::ui::EventType::KeyDown) {
            event.handled = true;
        }
    }
};

struct Fixture {
    Node root{1};
    StubStyles styles;
    // The bridge reads its provider through this slot (slice 2's contract since the
    // dangling-provider fix): a stable address whose value is set once here.
    StyleProvider* styles_slot = &styles;
    // The metrics slot (slice T4): null keeps the deterministic stub these selections pin.
    const tessera::ui::paint::PaintTextMetricsSource* metrics_slot = nullptr;
    tessera::hal::MemoryClipboard clipboard;
    EditController edit;
    TextInputRuntime runtime{edit};
    StaticSelectionBridge bridge{};
    InputRouter router;

    Fixture() {
        root.set_bounds({0, 0, 400, 400});
        bridge = tessera::ui::make_static_selection_bridge(&styles_slot, &metrics_slot, &clipboard);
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
    FieldNode* add_field(Node& parent, NodeId id, Rect bounds, std::string_view text) {
        auto owner = std::make_unique<FieldNode>(id);
        FieldNode* node = owner.get();
        node->runtime = &runtime;
        node->set_element_kind(ElementKind::TextInput);
        node->set_bounds(bounds);
        node->set_focusable(true);
        node->set_paint_data(text_payload(text));
        parent.add_child(std::move(owner));
        edit.set_text(text);
        edit.set_clipboard(&clipboard);
        runtime.attach(node);
        styles.set(id, styled({{"font-size", "16px"}}));
        return node;
    }
    ConsumingNode* add_consumer(Node& parent, NodeId id, Rect bounds) {
        auto owner = std::make_unique<ConsumingNode>(id);
        ConsumingNode* node = owner.get();
        node->set_bounds(bounds);
        node->set_focusable(true);
        parent.add_child(std::move(owner));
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
    void move(float x, float y, double t) {
        InputEvent event;
        event.type = InputEventType::PointerMove;
        event.x = x;
        event.y = y;
        event.pointer_id = 1;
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
    void select_all_chord(double t = 2.0) {
        key_down('A', Modifier::Control, t);
    }
    void copy_chord(double t = 3.0) {
        key_down('C', Modifier::Control, t);
    }

    [[nodiscard]] bool capture(std::vector<ScopeProbeEntry>& entries) const {
        return tessera::ui::detail::capture_scope_for_test(bridge, root, entries);
    }
};

// The run-top rule: nested contain resolves to the outermost of the contiguous run, a contain
// element under an auto parent scopes to itself, a node with no contain ancestor has no scope
// (the whole window), and a non-contain node between contains breaks the run.
bool test_scope_root_resolution() {
    Fixture fixture;
    Node* outer = fixture.add_box(fixture.root, 10, {0, 0, 400, 400});
    outer->set_user_select(UserSelect::Contain);
    Node* inner = fixture.add_box(*outer, 11, {0, 0, 400, 400});
    inner->set_user_select(UserSelect::Contain);
    Node* leaf = fixture.add_text(*inner, 12, {0, 0, 300, 24}, "inside", UserSelect::Contain);
    Node* lone = fixture.add_text(fixture.root, 13, {0, 40, 300, 24}, "lone", UserSelect::Contain);
    Node* plain = fixture.add_text(fixture.root, 14, {0, 60, 300, 24}, "plain");
    Node* broken_outer = fixture.add_box(fixture.root, 15, {0, 80, 400, 100});
    broken_outer->set_user_select(UserSelect::Contain);
    Node* bridge_box = fixture.add_box(*broken_outer, 16, {0, 80, 400, 100});
    Node* gap_leaf =
        fixture.add_text(*bridge_box, 17, {0, 80, 300, 24}, "gap", UserSelect::Contain);

    bool ok = expect(tessera::ui::selection_scope_root(*leaf) == outer,
                     "nested contain resolves to the outermost of the run");
    ok = expect(tessera::ui::selection_scope_root(*inner) == outer,
                "the inner contain element itself resolves to the outer") &&
         ok;
    ok = expect(tessera::ui::selection_scope_root(*lone) == lone,
                "a contain text node scopes to itself") &&
         ok;
    ok = expect(tessera::ui::selection_scope_root(*plain) == nullptr,
                "no contain ancestor means no scope (whole window)") &&
         ok;
    ok = expect(tessera::ui::selection_scope_root(*gap_leaf) == gap_leaf,
                "a non-contain ancestor breaks the run; the leaf scopes to itself") &&
         ok;
    ok = expect(leaf->text_selection_allowed(), "contain stays selectable") && ok;
    return ok;
}

// Ctrl+A anchored inside a contain scope installs the scope's extent: the first covered node's
// bytes in the controller (decoration published there only in this slice), indices covering
// every snapshot entry, `none` island absent, text outside the scope untouched.
bool test_ctrl_a_installs_scope_extent() {
    Fixture fixture;
    Node* scope = fixture.add_box(fixture.root, 10, {0, 0, 400, 120});
    scope->set_user_select(UserSelect::Contain);
    scope->set_focusable(true);
    Node* a = fixture.add_text(*scope, 11, {0, 0, 300, 24}, "alpha", UserSelect::Contain);
    Node* island = fixture.add_text(*scope, 12, {0, 40, 300, 24}, "island", UserSelect::None);
    Node* b = fixture.add_text(*scope, 13, {0, 80, 300, 24}, "bravo", UserSelect::Contain);
    Node* outside = fixture.add_text(fixture.root, 14, {0, 200, 300, 24}, "outside");

    // The click-then-Ctrl+A flow: a press on the scope box's empty band focuses it (the press
    // starts no single-node selection there - the box carries no text), and the chord's anchor
    // is that focused node, inside the contain run.
    fixture.press(390.0f, 110.0f, 1.0);
    fixture.release(390.0f, 110.0f, 1.05);
    bool ok = expect(fixture.router.focus_manager().focused() == scope,
                     "the press focused the scope box");
    fixture.select_all_chord(2.0);

    const auto& settled = fixture.router.static_selection();
    ok = expect(settled.extent, "Ctrl+A installs the extent form") && ok;
    ok = expect(settled.node == a->id() && settled.begin == 0 && settled.end == 5,
                "the anchor segment is the first covered node's whole text") &&
         ok;
    ok = expect(settled.scope_first == 0 && settled.scope_last == 1,
                "the extent covers the two selectable entries (none island skipped)") &&
         ok;
    ok = expect(settled.readable(), "the installed extent reads readable") && ok;
    ok = expect(a->paint_data()->decoration().has_value() &&
                    a->paint_data()->decoration()->selection_begin == 0 &&
                    a->paint_data()->decoration()->selection_end == 5,
                "the first node's decoration publishes its whole text") &&
         ok;
    ok = expect(b->paint_data()->decoration().has_value() &&
                    b->paint_data()->decoration()->selection_begin == 0 &&
                    b->paint_data()->decoration()->selection_end == 5,
                "fan-out paints the later covered node with its whole text (slice 3c)") &&
         ok;
    ok = expect(!outside->paint_data()->decoration().has_value(),
                "text outside the scope is untouched") &&
         ok;
    (void)island;
    return ok;
}

// No contain anywhere: Ctrl+A falls back to the whole window (the scene root) scope.
bool test_ctrl_a_window_fallback() {
    Fixture fixture;
    Node* a = fixture.add_text(fixture.root, 10, {0, 0, 300, 24}, "one");
    Node* b = fixture.add_text(fixture.root, 11, {0, 40, 300, 24}, "two two");
    (void)b;
    fixture.select_all_chord(2.0);
    const auto& settled = fixture.router.static_selection();
    bool ok = expect(settled.extent && settled.node == a->id(),
                     "the window scope anchors on the first entry");
    ok = expect(settled.scope_last == 1, "the whole window's text is covered") && ok;
    return ok;
}

// A focused editable's own Ctrl+A wins: the field consumed the chord, so no static extent is
// installed and the field's selection is its whole content (scope rule 1).
bool test_ctrl_a_editable_priority() {
    Fixture fixture;
    Node* scope = fixture.add_box(fixture.root, 10, {0, 0, 400, 120});
    scope->set_user_select(UserSelect::Contain);
    fixture.add_text(*scope, 11, {0, 0, 300, 24}, "static", UserSelect::Contain);
    FieldNode* field = fixture.add_field(fixture.root, 12, {0, 200, 200, 24}, "field text");
    (void)field;
    fixture.press(2.0f, 212.0f, 10.0);
    fixture.release(2.0f, 212.0f, 10.05);
    bool ok = expect(fixture.router.focus_manager().focused() != nullptr &&
                         fixture.router.focus_manager().focused()->id() == 12,
                     "the field holds focus");
    fixture.select_all_chord(11.0);
    ok = expect(fixture.router.static_selection().node == 0,
                "no static extent while the editable owns Ctrl+A") &&
         ok;
    const auto& buffer = fixture.edit.buffer();
    ok = expect(buffer.has_selection() && buffer.selection_start() == 0 &&
                    buffer.selection_end() == 10,
                "the editable selected its own content") &&
         ok;
    return ok;
}

// The chord spellings: Meta+A (no Control) installs, Ctrl+Meta+A does not, Alt-held does not.
bool test_ctrl_a_spellings() {
    Fixture fixture;
    fixture.add_text(fixture.root, 10, {0, 0, 300, 24}, "alpha");
    fixture.add_text(fixture.root, 11, {0, 40, 300, 24}, "bravo");

    fixture.key_down('A', Modifier::Meta, 2.0);
    bool ok = expect(fixture.router.static_selection().extent,
                     "Meta+A (macOS spelling) installs the extent");
    // Clear with a press on empty scene, then prove Ctrl+Meta installs nothing going in.
    fixture.press(390.0f, 390.0f, 3.0);
    fixture.release(390.0f, 390.0f, 3.05);
    ok = expect(fixture.router.static_selection().node == 0,
                "a press on empty scene cleared the extent") &&
         ok;
    fixture.key_down('A', Modifier::Control | Modifier::Meta, 4.0);
    ok = expect(fixture.router.static_selection().node == 0,
                "Ctrl+Meta+A installs nothing (the app's chord)") &&
         ok;
    fixture.key_down('A', Modifier::Alt | Modifier::Control, 5.0);
    ok = expect(fixture.router.static_selection().node == 0, "Alt-held Ctrl+A installs nothing") &&
         ok;
    fixture.key_down('A', Modifier::Control, 6.0);
    ok = expect(fixture.router.static_selection().extent, "plain Ctrl+A installs again") && ok;
    return ok;
}

// Unconsumed gating: a focused handler that consumes the chord keeps Ctrl+A for itself; the
// static extent installs only from the router's unconsumed default-action position.
bool test_ctrl_a_unconsumed_gating() {
    Fixture fixture;
    fixture.add_text(fixture.root, 10, {0, 0, 300, 24}, "alpha");
    fixture.add_text(fixture.root, 11, {0, 40, 300, 24}, "bravo");
    ConsumingNode* consumer = fixture.add_consumer(fixture.root, 12, {0, 200, 200, 24});
    (void)consumer;
    fixture.press(2.0f, 212.0f, 10.0);
    fixture.release(2.0f, 212.0f, 10.05);
    bool ok = expect(fixture.router.focus_manager().focused() != nullptr &&
                         fixture.router.focus_manager().focused()->id() == 12,
                     "the consuming node holds focus");
    fixture.select_all_chord(11.0);
    ok = expect(fixture.router.static_selection().node == 0,
                "a handler that consumed the chord blocks static Ctrl+A") &&
         ok;
    return ok;
}

// Copy of an extent joins its scope segments (slice 3c): the two window texts copy with
// exactly one newline between blocks and none trailing when the snapshot stamps a block
// boundary (two block containers); inline siblings in one block concatenate directly.
// A dead covered entry fails the whole copy (clipboard untouched, range dropped).
bool test_copy_of_extent_joins() {
    Fixture fixture;
    Node* block_a = fixture.add_box(fixture.root, 10, {0, 0, 400, 60});
    fixture.styles.set(10, styled({{"display", "block"}}));
    fixture.add_text(*block_a, 11, {0, 0, 300, 24}, "alpha");
    Node* block_b = fixture.add_box(fixture.root, 12, {0, 80, 400, 60});
    fixture.styles.set(12, styled({{"display", "block"}}));
    Node* bravo = fixture.add_text(*block_b, 13, {0, 80, 300, 24}, "bravo");
    fixture.select_all_chord(2.0);
    bool ok = expect(fixture.router.static_selection().extent, "extent installed");
    fixture.copy_chord(3.0);
    ok = expect(fixture.clipboard.text() == "alpha\nbravo",
                "copying an extent joins blocks with one newline between them (slice 3c)") &&
         ok;
    ok = expect(fixture.router.static_selection().extent,
                "the extent still stands after the copy") &&
         ok;
    // Kill the second covered node: the whole extent becomes unreadable, so the copy
    // writes nothing (the previous clipboard contents stand) and the range drops.
    (void)block_b->remove_child(*bravo);
    (void)fixture.clipboard.write_text("sentinel");
    fixture.copy_chord(4.0);
    ok =
        expect(fixture.clipboard.text() == "sentinel", "a dead covered entry copies nothing") && ok;
    ok = expect(fixture.router.static_selection().node == 0,
                "revalidate drops the extent whose later entry died") &&
         ok;

    // Same-block segments concatenate directly (no newline): two inline texts inside one
    // block container join with nothing between them.
    Fixture inline_fixture;
    Node* one_block = inline_fixture.add_box(inline_fixture.root, 10, {0, 0, 400, 60});
    inline_fixture.styles.set(10, styled({{"display", "block"}}));
    inline_fixture.add_text(*one_block, 11, {0, 0, 300, 24}, "alpha");
    inline_fixture.add_text(*one_block, 12, {0, 30, 300, 24}, "bravo");
    inline_fixture.select_all_chord(2.0);
    ok = expect(inline_fixture.router.static_selection().extent, "same-block extent installed") &&
         ok;
    inline_fixture.copy_chord(3.0);
    ok = expect(inline_fixture.clipboard.text() == "alphabravo",
                "same-block segments concatenate without a newline") &&
         ok;
    return ok;
}
// The installed extent's snapshot, read back through the probe seam: the bridge's entries name
// the window's selectable texts in document order with the `none` island absent. (The chord
// above anchored on the window fallback - no focus, no hover - so the snapshot is the root's;
// the probe re-captures over the root, which is the same scope.)
bool test_extent_snapshot_entries() {
    Fixture fixture;
    Node* a = fixture.add_text(fixture.root, 10, {0, 0, 300, 24}, "alpha");
    Node* island = fixture.add_text(fixture.root, 11, {0, 40, 300, 24}, "island", UserSelect::None);
    Node* b = fixture.add_text(fixture.root, 12, {0, 80, 300, 24}, "bravo");
    fixture.select_all_chord(2.0);
    bool ok = expect(fixture.router.static_selection().extent, "extent installed");
    std::vector<ScopeProbeEntry> entries;
    ok = expect(fixture.capture(entries), "probe capture succeeds") && ok;
    ok = expect(entries.size() == 2, "the none island is filtered from the snapshot") && ok;
    if (entries.size() == 2) {
        ok = expect(entries[0].id == a->id() && entries[1].id == b->id(),
                    "the snapshot names the selectable texts in document order") &&
             ok;
    }
    (void)island;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = test_scope_root_resolution() && ok;
    ok = test_ctrl_a_installs_scope_extent() && ok;
    ok = test_ctrl_a_window_fallback() && ok;
    ok = test_ctrl_a_editable_priority() && ok;
    ok = test_ctrl_a_spellings() && ok;
    ok = test_ctrl_a_unconsumed_gating() && ok;
    ok = test_copy_of_extent_joins() && ok;
    ok = test_extent_snapshot_entries() && ok;
    if (!ok) {
        tessera::testing::err() << "static_selection_select_all: failed\n";
        return 1;
    }
    tessera::testing::out() << "static_selection_select_all: ok\n";
    return 0;
}
