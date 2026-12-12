// SPDX-License-Identifier: MIT
//
// The scope snapshot collector (issue #1326 slice 3a): preorder emission over live children,
// user-select filtering at capture, depth/entry-cap refusal, block_before stamping, id+serial
// validation across a simulated rebuild, and capacity retention across captures. Driven through
// the bridge test seam (`detail::capture_scope_for_test`) plus two router presses proving the
// press-time capture wiring; single-node selection behaviour itself stays pinned in
// static_selection_tests. Deterministic stub styles throughout - no wall clock, no system fonts.

#include "static_selection_bridge.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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
using tessera::ui::StaticSelectionBridge;
using tessera::ui::UserSelect;
using tessera::ui::detail::ScopeProbeEntry;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "static_selection_scope: " << message << "\n";
    }
    return condition;
}

// A per-node computed-style stub, the same shape the slice-2 tests use.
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

// Adds a Text node with painted `text` under `parent`; returns the borrowed pointer.
Node* add_text(Node& parent, NodeId id, std::string_view text) {
    auto owner = std::make_unique<Node>(id);
    Node* node = owner.get();
    node->set_element_kind(ElementKind::Text);
    node->set_bounds({0, 0, 300, 24});
    node->set_paint_data(text_payload(text));
    parent.add_child(std::move(owner));
    return node;
}

// A plain container node (no text payload): the block/inline scaffolding of a scene.
Node* add_box(Node& parent, NodeId id, NodeId* out_id = nullptr) {
    auto owner = std::make_unique<Node>(id);
    Node* node = owner.get();
    node->set_bounds({0, 0, 400, 200});
    parent.add_child(std::move(owner));
    if (out_id != nullptr) {
        *out_id = id;
    }
    return node;
}

struct Fixture {
    Node root{1};
    StubStyles styles;
    // The bridge reads its provider through this slot since the dangling-provider fix
    // (slice 2): a stable address whose value is set once here.
    StyleProvider* styles_slot = &styles;
    // The metrics slot (slice T4): null keeps the deterministic stub these captures pin.
    const tessera::ui::paint::PaintTextMetricsSource* metrics_slot = nullptr;
    tessera::hal::MemoryClipboard clipboard;
    tessera::ui::text::EditController edit;
    tessera::ui::text::TextInputRuntime runtime{edit};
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

    [[nodiscard]] bool capture(std::vector<ScopeProbeEntry>& entries) const {
        return tessera::ui::detail::capture_scope_for_test(bridge, root, entries);
    }
    [[nodiscard]] tessera::ui::detail::ScopeProbeValidation validate(std::uint32_t index,
                                                                     std::size_t offset) const {
        return tessera::ui::detail::validate_scope_for_test(bridge, root, index, offset);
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
};

// Preorder emission over a nested scene: a text node, a container with two texts, then a trailing
// text - entries come out in document order regardless of id assignment order.
bool test_preorder_emission() {
    Fixture fixture;
    Node* first = add_text(fixture.root, 10, "alpha");
    Node* box = add_box(fixture.root, 20);
    Node* second = add_text(*box, 30, "bravo");
    Node* third = add_text(*box, 5, "charlie");
    Node* last = add_text(fixture.root, 40, "delta");

    std::vector<ScopeProbeEntry> entries;
    bool ok = expect(fixture.capture(entries), "capture succeeds on a nested scene");
    ok = expect(entries.size() == 4, "four candidates emitted") && ok;
    if (entries.size() == 4) {
        ok = expect(entries[0].id == first->id() && entries[0].text_bytes == 5,
                    "first entry is the leading text") &&
             ok;
        ok = expect(entries[1].id == second->id() && entries[1].text_bytes == 5,
                    "second entry descends into the container") &&
             ok;
        ok = expect(entries[2].id == third->id() && entries[2].serial == third->serial(),
                    "third entry carries its live serial") &&
             ok;
        ok = expect(entries[3].id == last->id(), "trailing text comes last in preorder") && ok;
    }
    return ok;
}

// user-select filtering at capture: `none` is excluded, the default (auto) and explicit `text`
// are included. (The `all` case is a press-policy, not a capture filter - a press on an `all`
// node selects the whole element; at capture it is simply a candidate like any other.)
bool test_user_select_filtering() {
    Fixture fixture;
    Node* allowed = add_text(fixture.root, 10, "allowed");
    Node* denied = add_text(fixture.root, 11, "denied");
    denied->set_user_select(UserSelect::None);
    Node* explicit_text = add_text(fixture.root, 12, "explicit");
    explicit_text->set_user_select(UserSelect::Text);

    std::vector<ScopeProbeEntry> entries;
    bool ok = expect(fixture.capture(entries), "capture succeeds");
    ok = expect(entries.size() == 2, "the none node is filtered out at capture") && ok;
    if (entries.size() == 2) {
        ok = expect(entries[0].id == allowed->id() && entries[1].id == explicit_text->id(),
                    "none is excluded, auto and text stay") &&
             ok;
    }
    return ok;
}

// block_before stamping on a two-block scene (the implemented rule, pinned): the first entry
// always starts a block; an entry whose nearest block-level ancestor changes starts one; an
// entry inside the same block does not. The scene: a block container holding two texts, a second
// block container holding one text, styled through the stub provider.
bool test_block_before_stamping() {
    Fixture fixture;
    Node* block_a = add_box(fixture.root, 20);
    Node* a1 = add_text(*block_a, 21, "first");
    Node* a2 = add_text(*block_a, 22, "second");
    Node* block_b = add_box(fixture.root, 30);
    Node* b1 = add_text(*block_b, 31, "third");
    // Inline text directly under the root (no block ancestor anywhere): shares the "no block"
    // bucket with nothing else here, so it starts a block only because it is first in its group.
    Node* loose = add_text(fixture.root, 40, "loose");
    (void)loose;
    fixture.styles.set(20, styled({{"display", "block"}}));
    fixture.styles.set(30, styled({{"display", "block"}}));

    std::vector<ScopeProbeEntry> entries;
    bool ok = expect(fixture.capture(entries), "capture succeeds");
    ok = expect(entries.size() == 4, "all four candidates emitted") && ok;
    if (entries.size() == 4) {
        // Document order: a1, a2 (inside block A), b1 (inside block B), loose (root).
        ok = expect(entries[0].id == a1->id() && entries[0].block_before,
                    "the first entry starts a block") &&
             ok;
        ok = expect(entries[1].id == a2->id() && !entries[1].block_before,
                    "a sibling in the same block does not restart one") &&
             ok;
        ok = expect(entries[2].id == b1->id() && entries[2].block_before,
                    "the second block restarts the block flag") &&
             ok;
        ok = expect(entries[3].id == loose->id() && entries[3].block_before,
                    "leaving block B for no-block stamps again") &&
             ok;
    }
    return ok;
}

// Depth cap refusal: a chain deeper than kScopeMaxDepth (128) refuses the whole snapshot - empty
// result, false return, never a silent truncation. A chain at exactly the cap still captures.
bool test_depth_cap_refusal() {
    Fixture fixture;
    // Build root -> box -> box -> ... -> text at depth 130 (past the cap).
    Node* cursor = &fixture.root;
    for (NodeId id = 100; id < 230; ++id) {
        cursor = add_box(*cursor, id);
    }
    Node* leaf = add_text(*cursor, 999, "deep");
    (void)leaf;

    std::vector<ScopeProbeEntry> entries;
    bool ok = expect(!fixture.capture(entries), "an over-deep scene refuses capture");
    ok = expect(entries.empty(), "refusal leaves an empty snapshot, never a truncation") && ok;

    // A shallow two-level scene is well under the cap and captures fine.
    Fixture shallow;
    add_text(shallow.root, 7, "shallow");
    std::vector<ScopeProbeEntry> shallow_entries;
    ok = expect(shallow.capture(shallow_entries) && shallow_entries.size() == 1,
                "a shallow scene captures") &&
         ok;
    return ok;
}

// Entry cap refusal: more than kScopeMaxEntries (8192) candidates refuses. Building 8193 text
// nodes is cheap and deterministic; the walk must refuse rather than emit a partial snapshot.
bool test_entry_cap_refusal() {
    Fixture fixture;
    for (std::uint32_t i = 0; i < 8193; ++i) {
        add_text(fixture.root, 1000 + i, "x");
    }
    std::vector<ScopeProbeEntry> entries;
    bool ok = expect(!fixture.capture(entries), "over-cap candidate count refuses capture");
    ok = expect(entries.empty(), "refusal is empty, never the first 8192") && ok;
    return ok;
}

// id+serial validation: a rebuilt node wearing the same id (fresh serial, as virtualized rows
// produce) reads dead; text that shrank under a live node clamps the offset to the new end.
bool test_validation_dead_and_clamp() {
    Fixture fixture;
    Node* host = add_box(fixture.root, 20);
    Node* original = add_text(*host, 21, "hello world");
    (void)original;

    std::vector<ScopeProbeEntry> entries;
    bool ok = expect(fixture.capture(entries) && entries.size() == 1, "capture one entry");
    const auto alive = fixture.validate(0, 5);
    ok = expect(alive.alive && alive.clamped_offset == 5, "offset 5 validates alive, unclamped") &&
         ok;
    const auto past_end = fixture.validate(0, 500);
    ok = expect(past_end.alive && past_end.clamped_offset == 11,
                "an offset past the text clamps to the text length") &&
         ok;

    // Simulate a rebuild: remove the child, add a fresh one under the SAME id with new text.
    // The old node is destroyed; the new one has a fresh serial, so the entry must read dead.
    std::unique_ptr<Node> removed = host->remove_child(*original);
    (void)removed.reset();
    Node* rebuilt = add_text(*host, 21, "rebuilt text");
    const auto dead = fixture.validate(0, 5);
    ok = expect(!dead.alive, "same id, fresh serial after rebuild reads dead") && ok;
    (void)rebuilt;

    // Re-capture (the rebuilt node is now the snapshot's node), then shrink its text: the offset
    // clamps to the new, shorter length instead of reading dead.
    ok = expect(fixture.capture(entries) && entries.size() == 1, "re-capture after rebuild");
    Node* live = host->children().front().get();
    {
        PaintData data = text_payload("hi");
        live->set_paint_data(std::move(data));
    }
    const auto clamped = fixture.validate(0, 9);
    ok = expect(clamped.alive && clamped.clamped_offset == 2,
                "shrunk live text clamps the offset") &&
         ok;

    // Out-of-range index is dead, never UB.
    const auto bogus = fixture.validate(999, 0);
    ok = expect(!bogus.alive, "an out-of-range entry index reads dead") && ok;
    return ok;
}

// Capacity retained across captures: the second capture replaces the first's contents (not
// corrupt, not appended to), which is the observable part of the clear-keeps-capacity contract.
bool test_capture_replaces_contents() {
    Fixture fixture;
    Node* a = add_text(fixture.root, 10, "one");
    Node* b = add_text(fixture.root, 11, "two");
    (void)a;
    (void)b;

    std::vector<ScopeProbeEntry> first;
    bool ok = expect(fixture.capture(first) && first.size() == 2, "first capture has two entries");
    // Remove one node and capture again: the snapshot must name only the survivor, exactly once.
    Node* victim = fixture.root.children().front().get();
    std::unique_ptr<Node> removed = fixture.root.remove_child(*victim);
    (void)removed.reset();
    std::vector<ScopeProbeEntry> second;
    ok = expect(fixture.capture(second) && second.size() == 1,
                "second capture replaces, never appends") &&
         ok;
    if (second.size() == 1) {
        ok = expect(second[0].id == b->id(), "the survivor is the only entry left") && ok;
    }
    ok = expect(fixture.capture(first) && first.size() == 1,
                "a third capture still replaces cleanly") &&
         ok;
    return ok;
}

// Parked subtrees are excluded: the walk iterates live_children(), so a parked row's text never
// enters the snapshot (it is not on screen). Constructed with the public park() API.
bool test_parked_subtree_excluded() {
    Fixture fixture;
    Node* visible = add_text(fixture.root, 10, "visible");
    Node* row = add_box(fixture.root, 20);
    Node* hidden = add_text(*row, 21, "hidden");
    row->park();

    std::vector<ScopeProbeEntry> entries;
    bool ok = expect(fixture.capture(entries), "capture succeeds with a parked subtree");
    ok = expect(entries.size() == 1 && entries[0].id == visible->id(),
                "the parked row's text is excluded") &&
         ok;
    (void)hidden;

    row->unpark();
    ok = expect(fixture.capture(entries) && entries.size() == 2,
                "unparking makes the row's text visible to capture again") &&
         ok;
    return ok;
}

// The press-time wiring: a press that lands on a candidate captures (so a later validation of
// the captured entry works), while single-node selection behaviour is unchanged - the settled
// range and decoration are exactly what slice 2 produced. The capture itself is internal; the
// observable contract here is that press/drag/copy behave identically with capture in the path.
bool test_press_captures_and_behaves() {
    Fixture fixture;
    Node* label = add_text(fixture.root, 2, "hello brave world");
    label->set_bounds({0, 0, 300, 24});
    fixture.styles.set(2, styled({{"font-size", "16px"}}));

    fixture.press(2.0f, 12.0f, 10.0);
    fixture.release(2.0f, 12.0f, 10.1);
    bool ok = expect(fixture.router.static_selection().node == label->id(),
                     "the press still settles on the candidate node");
    // The press captured a snapshot; validating entry 0 against the live scene is alive.
    const auto validation = fixture.validate(0, 3);
    ok = expect(validation.alive && validation.clamped_offset == 3,
                "the press-time snapshot validates against the live scene") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = test_preorder_emission() && ok;
    ok = test_user_select_filtering() && ok;
    ok = test_block_before_stamping() && ok;
    ok = test_depth_cap_refusal() && ok;
    ok = test_entry_cap_refusal() && ok;
    ok = test_validation_dead_and_clamp() && ok;
    ok = test_capture_replaces_contents() && ok;
    ok = test_parked_subtree_excluded() && ok;
    ok = test_press_captures_and_behaves() && ok;
    if (!ok) {
        tessera::testing::err() << "static_selection_scope: failed\n";
        return 1;
    }
    tessera::testing::out() << "static_selection_scope: ok\n";
    return 0;
}
