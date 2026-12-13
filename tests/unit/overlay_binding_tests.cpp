// SPDX-License-Identifier: MIT
//
// OverlayBinding (docs/design/overlay-lowering.md, issues #1048 and #1059) through a real AppHost:
// the `open` prop opens and closes the entry on edges, the content is the owner's builder, the
// anchor is a node id, and a host dismissal reaches the owner without the binding reopening.

#include "overlay_test_fixture.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/overlay/overlay_binding.hpp"

namespace {

using namespace overlay_test;
using tessera::ui::OverlayAlign;
using tessera::ui::OverlayAnchor;
using tessera::ui::OverlayBinding;
using tessera::ui::OverlayDismissReason;
using tessera::ui::OverlayPlacement;
using tessera::ui::OverlaySide;

constexpr NodeId kAnchor = 9;
constexpr NodeId kContent = 20;

bool near(float a, float b) {
    return std::fabs(a - b) < 0.5f;
}

Node& add_anchor(Fixture& f) {
    Node* base_button = f.root.children()[0]->children()[0].get();
    Node& anchor = base_button->add_child(std::make_unique<Node>(kAnchor));
    anchor.set_element_kind("View");
    anchor.set_class_name("box");
    return anchor;
}

void test_open_prop_edges() {
    Fixture f;
    f.frame();
    OverlaySpec base;
    base.id = "pop";
    OverlayBinding binding(f.host->overlays(), base);
    int builds = 0;
    binding.set_content([&builds](Node& content) {
        ++builds;
        box(content, kContent);
    });
    binding.update(false);
    f.frame();
    expect(builds == 0 && f.host->overlays().size() == 0, "a false prop opens nothing");

    binding.update(true);
    binding.update(true);
    f.frame();
    expect(builds == 1 && binding.is_open(), "the false to true edge opens once");
    expect(f.host->overlays().content(binding.handle()) != nullptr, "the owner's content mounted");

    binding.update(false);
    f.frame();
    expect(!binding.is_open() && f.host->overlays().size() == 0, "the true to false edge closes");
    binding.update(true);
    f.frame();
    expect(builds == 2 && binding.is_open(), "it reopens on the next edge");
}

void test_anchor_and_layer() {
    Fixture f;
    add_anchor(f);
    f.frame();
    OverlaySpec base;
    base.layer = OverlayLayer::Overlay;
    OverlayPlacement where;
    where.side = tessera::ui::OverlaySide::Bottom;
    base.placement = where;
    OverlayBinding binding(f.host->overlays(), base);
    binding.set_content([](Node& content) { box(content, kContent); });
    binding.set_anchor(kAnchor);
    binding.update(true);
    f.frame();
    Node* content = f.host->overlays().content(binding.handle());
    expect(content != nullptr && near(content->world_bounds().y, 100.0f),
           "the anchor node places the content below it");
}

void test_dismissal_reaches_owner() {
    Fixture f;
    f.frame();
    OverlayBinding binding(f.host->overlays(), {});
    binding.set_content([](Node& content) { box(content, kContent); });
    OverlayDismissReason seen = OverlayDismissReason::Back;
    int dismissed = 0;
    binding.set_on_dismiss([&](OverlayDismissReason reason) {
        seen = reason;
        ++dismissed;
    });
    binding.update(true);
    f.frame();
    expect(f.host->overlays().handle_escape(), "Escape dismisses the overlay");
    f.frame();
    expect(dismissed == 1 && seen == OverlayDismissReason::Escape,
           "the owner hears the reason once");
    expect(!binding.is_open() && f.host->overlays().size() == 0, "the binding forgot the entry");
    binding.update(true);
    f.frame();
    expect(!binding.is_open(), "the prop still true: no reopen until it goes false and true");
    binding.update(false);
    binding.update(true);
    f.frame();
    expect(binding.is_open(), "a new edge opens again");
    binding.update(false);
    f.frame();
    expect(dismissed == 1, "closing through the prop is not a dismissal");
}

void test_destruction_closes() {
    Fixture f;
    f.frame();
    {
        OverlayBinding binding(f.host->overlays(), {});
        binding.set_content([](Node& content) { box(content, kContent); });
        binding.update(true);
        f.frame();
        expect(f.host->overlays().size() == 1, "open while the binding lives");
    }
    f.frame();
    expect(f.host->overlays().size() == 0, "destroying the owner closes the entry");
}

// ADR-081: the owner built its own subtree into the content; the unmount hook lifts it out before
// the host destroys the content root, on the prop edge, on a dismissal, and not after destruction.
void test_unmount_hook_returns_the_content() {
    Fixture f;
    f.frame();
    std::unique_ptr<Node> owned = std::make_unique<Node>(kContent);
    Node* live = nullptr;
    int unmounts = 0;
    {
        OverlayBinding binding(f.host->overlays(), {});
        binding.set_content([&](Node& content) {
            content.add_child(std::move(owned));
            live = content.children().back().get();
        });
        binding.set_unmount([&](Node& content) {
            ++unmounts;
            owned = content.remove_child(*live);
            live = nullptr;
        });
        binding.update(true);
        f.frame();
        expect(live != nullptr && !owned, "the content is in the host while open");
        binding.update(false);
        f.frame();
        expect(unmounts == 1 && owned && live == nullptr, "the prop edge hands the content back");

        binding.update(true);
        f.frame();
        expect(live != nullptr && !owned, "the same subtree mounts again");
        f.host->overlays().handle_escape();
        f.frame();
        expect(unmounts == 2 && owned, "a dismissal hands the content back too");

        binding.update(false);
        binding.update(true);
        f.frame();
        expect(live != nullptr, "mounted for the last time");
    }
    f.frame();
    expect(unmounts == 2, "after destruction the hook is not called");
    expect(f.host->overlays().size() == 0, "the entry closed with its owner");
}

// ADR-100: the reactive options are read at the open edge, and a bad token keeps the fallback.
void test_reactive_options() {
    using tessera::ui::OverlayAlign;
    using tessera::ui::OverlaySide;
    expect(tessera::ui::overlay_side_from_token("top", OverlaySide::Bottom) == OverlaySide::Top &&
               tessera::ui::overlay_side_from_token("end", OverlaySide::Bottom) ==
                   OverlaySide::End &&
               tessera::ui::overlay_side_from_token("sideways", OverlaySide::Start) ==
                   OverlaySide::Start,
           "side tokens map, an unknown one keeps the fallback");
    expect(
        tessera::ui::overlay_align_from_token("end", OverlayAlign::Center) == OverlayAlign::End &&
            tessera::ui::overlay_align_from_token("", OverlayAlign::Start) == OverlayAlign::Start,
        "align tokens map, an unknown one keeps the fallback");

    Fixture f;
    Node& anchor = add_anchor(f);
    f.frame();
    OverlayBinding binding(f.host->overlays(), {});
    binding.set_content([](Node& content) { box(content, kContent); });
    binding.set_anchor(kAnchor);
    binding.set_side(OverlaySide::Bottom);
    binding.set_gap(0.0f);
    binding.set_dismiss_on_escape(false);
    binding.update(true);
    f.frame();
    Node* below = f.host->overlays().content(binding.handle());
    expect(below != nullptr && near(below->world_bounds().y, 100.0f), "side bottom places below");
    expect(!f.host->overlays().handle_escape() && binding.is_open(),
           "dismissOnEscape=false keeps the entry open on Escape");

    binding.update(false);
    f.frame();
    binding.set_side(OverlaySide::End);
    binding.set_dismiss_on_escape(true);
    binding.update(true);
    f.frame();
    Node* beside = f.host->overlays().content(binding.handle());
    const auto anchor_box = anchor.world_bounds();
    expect(beside != nullptr && beside->world_bounds().x >= anchor_box.x + anchor_box.width - 0.5f,
           "the new side applies on reopen: the content now sits past the anchor's end edge");
    expect(f.host->overlays().handle_escape(), "dismissOnEscape=true dismisses on Escape");
}

// Issue #1327: `set_anchor_point` places via a zero-size rect anchor at that window point -- the
// context menu's press point -- in preference to any node anchor; side/align/gap then place the
// box against the point exactly as against a node.
void test_anchor_point() {
    Fixture f;
    add_anchor(f);
    f.frame();
    OverlayBinding binding(f.host->overlays(), {});
    binding.set_content([](Node& content) { box(content, kContent); });
    binding.set_anchor(kAnchor);
    binding.set_side(OverlaySide::Bottom);
    binding.set_align(OverlayAlign::Start);
    binding.set_gap(0.0f);
    // The point wins over the node anchor written just before it (the last anchor written wins).
    binding.set_anchor_point(150.0f, 120.0f);
    binding.update(true);
    f.frame();
    Node* content = f.host->overlays().content(binding.handle());
    expect(content != nullptr, "the point-anchored content mounted");
    if (content != nullptr) {
        const auto bounds = content->world_bounds();
        expect(near(bounds.y, 120.0f), "the content sits below the point (side bottom, gap 0)");
        expect(near(bounds.x, 150.0f), "the content aligns to the point's x (align start)");
    }

    // A change while open does not move the entry; close and reopen to apply it (the reactive
    // options' rule).
    binding.set_anchor_point(250.0f, 200.0f);
    f.frame();
    Node* still = f.host->overlays().content(binding.handle());
    expect(still != nullptr && near(still->world_bounds().y, 120.0f),
           "rewriting the point while open leaves the entry where it is");

    binding.update(false);
    f.frame();
    binding.update(true);
    f.frame();
    Node* moved = f.host->overlays().content(binding.handle());
    expect(moved != nullptr && near(moved->world_bounds().y, 200.0f) &&
               near(moved->world_bounds().x, 250.0f),
           "the new point applies on reopen");
    binding.update(false);
    f.frame();

    // set_anchor(0) keeps the point: a generated update writes the ref read and the point on the
    // same frame, in that order.
    OverlayBinding keep_point(f.host->overlays(), {});
    keep_point.set_content([](Node& content) { box(content, kContent); });
    keep_point.set_anchor_point(80.0f, 60.0f);
    keep_point.set_anchor(0);
    keep_point.set_side(OverlaySide::Bottom);
    keep_point.set_align(OverlayAlign::Start);
    keep_point.set_gap(0.0f);
    keep_point.update(true);
    f.frame();
    Node* kept = f.host->overlays().content(keep_point.handle());
    expect(kept != nullptr && near(kept->world_bounds().x, 80.0f) &&
               near(kept->world_bounds().y, 60.0f),
           "set_anchor(0) after the point keeps the point anchor");
}

// The binding's `focus_first` never descends synchronously: a handler runs ahead of the
// `apply_state` carrying its change, so even on a mounted entry the request stays pending for
// the host's per-frame `apply_focus`. A scope write while open retargets the live entry, so a
// descent requested against a subtree that changed inside the open entry (a swapped panel)
// lands in the new interior, not in the scope snapshotted at the open edge.
void test_focus_first_defers_and_retargets() {
    Fixture f;
    tessera::ui::FocusManager focus;
    focus.set_root(f.root);
    f.host->attach_focus_manager(focus);
    Node* base_button = f.root.children()[0]->children()[0].get();
    focus.request_focus(base_button);

    constexpr NodeId kScopeA = 40;
    constexpr NodeId kRowA = 41;
    constexpr NodeId kScopeB = 42;
    constexpr NodeId kRowB = 43;
    bool swapped = false;
    OverlayBinding binding(f.host->overlays(), [&] {
        OverlaySpec base;
        base.layer = OverlayLayer::Overlay;
        base.focus = tessera::ui::OverlayFocus::First;
        return base;
    }());
    binding.set_content([&](Node& content) {
        Node& scope = content.add_child(std::make_unique<Node>(swapped ? kScopeB : kScopeA));
        scope.set_element_kind("View");
        box(scope, swapped ? kRowB : kRowA, true);
    });
    binding.set_first_focusable_id(kScopeA);
    binding.update(true);
    f.frame();
    expect(focus.focused() == base_button, "a First entry opens without taking focus");

    // A descent requested mid-handler stays pending: focus has not moved yet.
    expect(!binding.focus_first(&focus), "a binding descent reports pending, not moved");
    expect(focus.focused() == base_button, "a pending descent moves nothing synchronously");
    // The next frame's drain resolves it, into the scope named at the open edge.
    expect(f.host->overlays().apply_focus(), "the frame drain moves focus in");
    expect(focus.focused() != nullptr && focus.focused()->id() == kRowA,
           "the drain lands on the first focusable of the named scope");

    // The interior swaps while the entry stays open: the handler asks again, and the scope
    // write that follows it (the generated update's, after apply_state) retargets the entry.
    // Focus first returns to the input, as the generated update's focused-panel detach would
    // find it (the manager resolves a detached target by id on its next operation); the new
    // interior is built beside the old and the old removed after, so the content shell never
    // holds a scope the pending descent could resolve through mid-swap.
    focus.request_focus(base_button);
    Node* content = f.host->overlays().content(binding.handle());
    expect(content != nullptr, "the entry is still open for the swap");
    if (content != nullptr) {
        Node& scope = content->add_child(std::make_unique<Node>(kScopeB));
        scope.set_element_kind("View");
        box(scope, kRowB, true);
        static_cast<void>(content->remove_child(*content->children().front()));
    }
    swapped = true;
    expect(!binding.focus_first(&focus), "the swap descent also stays pending");
    binding.set_first_focusable_id(kScopeB);
    expect(f.host->overlays().apply_focus(), "the drain resolves the swap descent");
    expect(focus.focused() != nullptr && focus.focused()->id() == kRowB,
           "the descent lands in the swapped-in interior");
    expect(!f.host->overlays().set_first_focusable_id(binding.handle(), 0),
           "a zero scope id is refused");
    binding.update(false);
    f.frame();
    expect(focus.focused() == base_button, "the close restores the input");
}

} // namespace

int main() {
    suite = "overlay_binding";
    test_open_prop_edges();
    test_anchor_and_layer();
    test_dismissal_reaches_owner();
    test_destruction_closes();
    test_unmount_hook_returns_the_content();
    test_reactive_options();
    test_anchor_point();
    test_focus_first_defers_and_retargets();
    if (failures != 0) {
        tessera::testing::err() << "overlay_binding: " << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
