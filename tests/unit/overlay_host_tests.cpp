// SPDX-License-Identifier: MIT
//
// Overlay layers (issue #302, docs/specs/overlays-and-layers-v1.md): layer order, (priority,
// open order) inside a layer, handle lifetime, frame-boundary opens and closes, hit-test order, the
// modal scrim, focus trap and restore, the semantics tree, mount failures and an idle host. The
// scene is a real AppHost, so layout and style come from the shipped pipeline.

#include "overlay_test_fixture.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/overlay/placement.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <stdexcept>

namespace {

using namespace overlay_test;

void test_lazy_and_frame_boundary() {
    Fixture f;
    f.frame();
    expect(f.root.children().size() == 1, "a scene that opens nothing gains no nodes");
    expect(f.host->overlays().layer_node(OverlayLayer::Modal) == nullptr,
           "no layer node before the first entry");

    int mounts = 0;
    OverlaySpec s = spec("menu", OverlayLayer::Overlay, 100);
    s.mount = [&mounts](Node& content) {
        ++mounts;
        box(content, 100);
    };
    const OverlayHandle handle = f.host->open_overlay(std::move(s));
    expect(static_cast<bool>(handle), "the handle is valid at once");
    expect(mounts == 0 && !f.host->overlays().is_open(handle), "nothing mounts mid-frame");
    expect(f.root.children().size() == 1, "the tree is untouched until the frame boundary");
    expect(f.host->overlays().size() == 1, "a pending entry counts");

    const auto frame = f.frame();
    expect(mounts == 1 && f.host->overlays().is_open(handle), "the next frame mounts it once");
    expect(frame.tick.needs_layout, "mounting asks for layout");
    expect(f.host->overlays().content(handle) != nullptr, "the content root is reachable");
    Node* layer = f.host->overlays().layer_node(OverlayLayer::Overlay);
    expect(layer != nullptr && f.root.children().size() == 2 && f.root.children()[1].get() == layer,
           "the layer is a child of the root after the base content");
    expect(layer != nullptr && layer->world_bounds().width == 400.0f &&
               layer->world_bounds().height == 800.0f,
           "a layer fills the window");
    f.frame();
    expect(mounts == 1, "a settled entry is not mounted again");
}

void test_layer_order_and_hit_testing() {
    Fixture f;
    // Opened out of order on purpose: stacking comes from the layer, not from the open order.
    const auto toast = f.host->open_overlay(spec("toast", OverlayLayer::Toast, 40));
    const auto overlay = f.host->open_overlay(spec("overlay", OverlayLayer::Overlay, 10));
    const auto tooltip = f.host->open_overlay(spec("tooltip", OverlayLayer::Tooltip, 30));
    f.frame();
    Node* hit = f.hit(10, 10);
    expect(hit != nullptr && hit->id() == 40, "the toast layer is hit first");
    f.host->close_overlay(toast);
    f.frame();
    hit = f.hit(10, 10);
    expect(hit != nullptr && hit->id() == 30, "closing the toast reveals the tooltip");
    f.host->close_overlay(tooltip);
    f.frame();
    hit = f.hit(10, 10);
    expect(hit != nullptr && hit->id() == 10, "then the overlay layer");
    f.host->close_overlay(overlay);
    f.frame();
    hit = f.hit(10, 10);
    expect(hit != nullptr && hit->id() == kBaseButton, "then the base content");
    hit = f.hit(300, 300);
    expect(hit != nullptr && hit->id() == kBaseButton,
           "an empty layer never shadows the base content");
}

void test_priority_inside_a_layer() {
    Fixture f;
    f.host->open_overlay(spec("high", OverlayLayer::Overlay, 20, 5));
    f.host->open_overlay(spec("low", OverlayLayer::Overlay, 21, 1));
    f.host->open_overlay(spec("high-later", OverlayLayer::Overlay, 22, 5));
    f.frame();
    Node* layer = f.host->overlays().layer_node(OverlayLayer::Overlay);
    expect(layer != nullptr && layer->children().size() == 3, "three entries in the layer");
    Node* hit = f.hit(10, 10);
    expect(hit != nullptr && hit->id() == 22,
           "higher priority paints above; equal priority keeps the open order");
    if (layer != nullptr && layer->children().size() == 3) {
        auto content_box = [&](std::size_t index) {
            // wrapper -> content -> box
            return layer->children()[index]->children()[0]->children()[0]->id();
        };
        expect(content_box(0) == 21 && content_box(1) == 20 && content_box(2) == 22,
               "entries are ordered by (priority, open order)");
    }
}

void test_handle_lifetime_and_close_if() {
    Fixture f;
    expect(!f.host->close_overlay(OverlayHandle{}), "an empty handle closes nothing");

    int mounts = 0;
    OverlaySpec never = spec("never", OverlayLayer::Overlay, 60);
    never.mount = [&mounts](Node&) { ++mounts; };
    const auto early = f.host->open_overlay(std::move(never));
    expect(f.host->close_overlay(early), "a pending entry can be closed");
    expect(!f.host->close_overlay(early), "closing twice reports false");
    f.frame();
    expect(mounts == 0, "closed before the boundary: it never mounts");
    expect(!f.host->overlays().is_open(early) && f.host->overlays().content(early) == nullptr &&
               f.host->overlays().size() == 0,
           "and leaves no entry behind");

    const auto first = f.host->open_overlay(spec("menu.a", OverlayLayer::Overlay, 61));
    f.host->open_overlay(spec("menu.b", OverlayLayer::Overlay, 62));
    f.host->open_overlay(spec("other", OverlayLayer::Toast, 63));
    f.frame();
    const std::size_t closed = f.host->overlays().close_if(
        [](const OverlayInfo& info) { return info.id.starts_with("menu."); });
    expect(closed == 2, "close_if reports what it closed");
    expect(f.host->overlays().size() == 1, "closing entries stop counting at once");
    f.frame();
    expect(!f.host->overlays().is_open(first), "a closed handle is no longer open");
    expect(!f.host->close_overlay(first), "a stale handle is a no-op");
    expect(f.host->overlays().layer_node(OverlayLayer::Overlay)->children().empty(),
           "the closed entries' nodes are gone");
    Node* hit = f.hit(10, 10);
    expect(hit != nullptr && hit->id() == 63, "the toast stays");
    expect(f.host->overlays().close_all() == 1, "close_all closes the rest");
    f.frame();
    expect(f.host->overlays().size() == 0, "nothing is left");
}

void test_reentrant_open_and_failure() {
    Fixture f;
    OverlaySpec outer = spec("outer", OverlayLayer::Overlay, 70);
    outer.mount = [&f](Node& content) {
        box(content, 70);
        f.host->overlays().open(spec("inner", OverlayLayer::Tooltip, 71));
    };
    f.host->open_overlay(std::move(outer));
    f.frame();
    Node* hit = f.hit(10, 10);
    expect(f.host->overlays().size() == 2 && hit != nullptr && hit->id() == 71,
           "an overlay opened from a mount callback lands in the same frame");

    OverlaySpec bad = spec("bad", OverlayLayer::Modal, 72);
    bad.mount = [](Node&) { throw std::runtime_error("content failed"); };
    f.host->open_overlay(std::move(bad));
    f.frame();
    expect(f.host->overlays().failed_count() == 1, "a throwing mount is counted");
    expect(f.host->overlays().layer_node(OverlayLayer::Modal) == nullptr,
           "and leaves nothing in the scene");
    expect(f.host->overlays().size() == 2, "the failed entry is dropped");
}

// Section 10.3: a non-modal overlay takes focus after layout and gives it back on close.
void test_non_modal_focus_and_restore() {
    Fixture f;
    FocusManager focus;
    focus.set_root(f.root);
    f.host->attach_focus_manager(focus);
    Node* base_button = f.root.children().front()->children().front().get();
    focus.request_focus(base_button);
    tessera::ui::InputEvent key_down;
    key_down.type = tessera::ui::InputEventType::KeyDown;
    focus.note_input(key_down); // opened from the keyboard: first focus and restore are ringed
    const auto ringed = [&focus] {
        return tessera::ui::style::has_state(focus.focused()->pseudo_state(),
                                             tessera::ui::style::PseudoState::FocusVisible);
    };

    OverlaySpec popover = spec("pop", OverlayLayer::Overlay, 120, 0, true);
    popover.focus = tessera::ui::OverlayFocus::Content;
    const OverlayHandle handle = f.host->open_overlay(std::move(popover));
    OverlaySpec quiet = spec("quiet", OverlayLayer::Overlay, 121, 0, true);
    f.host->open_overlay(std::move(quiet));
    f.frame();
    expect(focus.focused() != nullptr && focus.focused()->id() == 120,
           "focus moves to the first focusable node of the content");
    expect(ringed(), "the first focus of a keyboard-opened overlay shows the ring");

    f.host->close_overlay(handle);
    f.frame();
    expect(focus.focused() == base_button, "closing restores the previous focus target");
    expect(ringed(), "the restored focus shows the ring");

    // A user who moved focus elsewhere is not pulled back.
    OverlaySpec again = spec("again", OverlayLayer::Overlay, 122, 0, true);
    again.focus = tessera::ui::OverlayFocus::Content;
    const OverlayHandle second = f.host->open_overlay(std::move(again));
    f.frame();
    focus.request_focus(base_button);
    f.host->close_overlay(second);
    f.frame();
    expect(focus.focused() == base_button, "focus that left the overlay stays put");

    // Tooltips and toasts never take focus, whatever they ask for.
    OverlaySpec tip = spec("tip", OverlayLayer::Tooltip, 123, 0, true);
    tip.focus = tessera::ui::OverlayFocus::Content;
    f.host->open_overlay(std::move(tip));
    f.frame();
    expect(focus.focused() == base_button, "a tooltip never takes focus");
}

// OverlayFocus::First: opening takes no focus (a listbox that opens while typing), a later
// focus_first descends into the named subtree, a request made before mount stays pending for
// the per-frame apply_focus, and the close restores the input while focus is still inside.
void test_first_focus_policy() {
    Fixture f;
    FocusManager focus;
    focus.set_root(f.root);
    f.host->attach_focus_manager(focus);
    Node* base_button = f.root.children().front()->children().front().get();
    focus.request_focus(base_button);

    // The popup content: a wrapper (the generated child's subtree root) holding two focusable
    // rows, so the descent by subtree id is what lands on the first row, not the wrapper.
    const NodeId kScope = 140;
    const NodeId kRowA = 141;
    const NodeId kRowB = 142;
    OverlaySpec popup = spec("listbox", OverlayLayer::Overlay, 139);
    popup.focus = tessera::ui::OverlayFocus::First;
    popup.first_focusable_id = kScope;
    popup.mount = [kScope](Node& content) {
        Node& scope = content.add_child(std::make_unique<Node>(kScope));
        scope.set_element_kind("View");
        box(scope, kRowA, true);
        box(scope, kRowB, true);
    };
    const OverlayHandle handle = f.host->open_overlay(std::move(popup));
    f.frame();
    expect(focus.focused() == base_button,
           "a First popup opens without taking focus (typing keeps it in the input)");

    expect(f.host->overlays().focus_first(handle), "focus_first descends into the mounted popup");
    expect(focus.focused() != nullptr && focus.focused()->id() == kRowA,
           "focus lands on the first row of the named subtree");

    f.host->close_overlay(handle);
    f.frame();
    expect(focus.focused() == base_button, "closing returns focus to the input");

    // A request made before the entry mounts (the ArrowDown that opens this very popup) stays
    // pending and the next apply_focus resolves it.
    OverlaySpec pending = spec("listbox2", OverlayLayer::Overlay, 149);
    pending.focus = tessera::ui::OverlayFocus::First;
    pending.first_focusable_id = kScope;
    pending.mount = [kScope](Node& content) {
        Node& scope = content.add_child(std::make_unique<Node>(kScope));
        scope.set_element_kind("View");
        box(scope, kRowA, true);
        box(scope, kRowB, true);
    };
    const OverlayHandle second = f.host->open_overlay(std::move(pending));
    f.host->overlays().request_first_focus(second);
    f.frame();
    expect(focus.focused() != nullptr && focus.focused()->id() == kRowA,
           "a pending First request resolves at the frame drain");

    // Focus that left the popup is not pulled back by the close.
    focus.request_focus(base_button);
    f.host->close_overlay(second);
    f.frame();
    expect(focus.focused() == base_button, "focus that left the popup stays put on close");

    // A non-First entry ignores both calls.
    OverlaySpec plain = spec("plain", OverlayLayer::Overlay, 150, 0, true);
    const OverlayHandle third = f.host->open_overlay(std::move(plain));
    f.frame();
    f.host->overlays().request_first_focus(third);
    expect(!f.host->overlays().focus_first(third) && focus.focused() == base_button,
           "focus_first is a no-op for a non-First entry");
}

// Section 10.3: a failed mount is reported and can fall back to deterministic content.
void test_failed_mount_fallback_and_report() {
    Fixture f;
    std::string reported;
    OverlayHandle reported_handle;
    OverlaySpec bad = spec("bad", OverlayLayer::Overlay, 130);
    bad.mount = [](Node& content) {
        box(content, 130);
        throw std::runtime_error("boom");
    };
    bad.on_failure = [&](OverlayHandle handle, std::string_view message) {
        reported_handle = handle;
        reported = std::string(message);
    };
    bad.fallback = [](Node& content) { box(content, 131); };
    const OverlayHandle handle = f.host->open_overlay(std::move(bad));
    f.frame();
    expect(reported == "mount threw: boom" && reported_handle == handle,
           "the failure is reported with a deterministic message");
    expect(f.host->overlays().last_failure() == "mount threw: boom", "last_failure keeps it");
    expect(f.host->overlays().failed_count() == 1, "the failure is counted");
    expect(f.host->overlays().is_open(handle), "the entry stays open with the fallback");
    Node* content = f.host->overlays().content(handle);
    expect(content != nullptr && content->children().size() == 1 &&
               content->children().front()->id() == 131,
           "the partial content is replaced by the fallback");

    OverlaySpec worse = spec("worse", OverlayLayer::Overlay, 132);
    worse.mount = [](Node&) { throw 7; };
    worse.fallback = [](Node&) { throw std::runtime_error("fallback failed"); };
    int reports = 0;
    worse.on_failure = [&](OverlayHandle, std::string_view message) {
        ++reports;
        expect(message == "mount threw a non-standard exception", "non-standard throws report");
    };
    const OverlayHandle dropped = f.host->open_overlay(std::move(worse));
    f.frame();
    expect(reports == 1 && !f.host->overlays().is_open(dropped),
           "a fallback that throws too drops the entry, reported once");
}

void test_modal_blocks_pointer_and_traps_focus() {
    Fixture f;
    InputRouter router;
    FocusManager& focus = router.focus_manager();
    focus.set_root(f.root);
    Node* base_button = f.root.children()[0]->children()[0].get();
    focus.request_focus(base_button);

    const auto dialog = f.host->open_overlay(spec("confirm", OverlayLayer::Modal, 50, 0, true));
    f.frame();
    expect(f.host->overlays().content(dialog) != nullptr &&
               f.host->overlays().top_modal() == dialog,
           "the dialog is up");
    Node* centre = f.hit(200, 400);
    expect(centre != nullptr && centre->id() == 50, "the dialog content takes its own hits");
    Node* outside = f.hit(10, 10);
    expect(outside != nullptr && outside->class_name() == "tessera-overlay-scrim",
           "everything else lands on the scrim, so the base is inert for the pointer");

    focus.sync_focus_trap(f.root);
    expect(focus.focused() != nullptr && focus.focused()->id() == 50,
           "focus moves into the dialog");
    expect(!focus.allows_focus(*base_button), "the base is not focusable behind it");
    InputEvent tab;
    tab.type = InputEventType::KeyDown;
    tab.key = key::kTab;
    router.dispatch(f.root, tab);
    expect(focus.focused() != nullptr && focus.focused()->id() == 50, "Tab stays inside");

    f.host->close_overlay(dialog);
    f.frame();
    focus.sync_focus_trap(f.root);
    expect(focus.focused() == base_button, "closing restores the focus held before");
    Node* hit = f.hit(10, 10);
    expect(hit != nullptr && hit->id() == kBaseButton, "and the base takes hits again");
}

void test_modal_semantics() {
    Fixture f;
    const auto dialog = f.host->open_overlay(spec("confirm", OverlayLayer::Modal, 50));
    f.host->open_overlay(spec("saved", OverlayLayer::Toast, 51));
    f.frame();
    a11y_test::StubStyles styles;
    tessera::ui::a11y::A11ySnapshot snapshot;
    const auto stats = a11y_test::build(f.root, styles, snapshot);
    expect(!has_id(snapshot, kBase) && !has_id(snapshot, kBaseButton),
           "the page behind a modal is hidden from the semantics tree");
    expect(stats.skipped_inert > 0, "and counted as inert");
    expect(has_id(snapshot, 50), "the dialog content is exposed");
    expect(has_id(snapshot, 51), "a toast above the dialog stays exposed");
    const Node* content = f.host->overlays().content(dialog);
    bool named = false;
    for (const auto& node : snapshot.nodes) {
        if (content != nullptr && node.id == content->id()) {
            named = node.role == tessera::ui::a11y::Role::Dialog &&
                    tessera::ui::a11y::name_of(node) == "confirm";
        }
    }
    expect(named, "the dialog is announced as a dialog with its name");

    f.host->close_overlay(dialog);
    f.frame();
    a11y_test::build(f.root, styles, snapshot);
    expect(has_id(snapshot, kBase), "closing the dialog brings the page back");
}

void test_top_modal_and_idle() {
    Fixture f;
    f.host->open_overlay(spec("a", OverlayLayer::Modal, 80, 1));
    const auto top = f.host->open_overlay(spec("b", OverlayLayer::Modal, 81, 2));
    f.host->open_overlay(spec("c", OverlayLayer::Modal, 82, 0));
    f.frame();
    expect(f.host->overlays().top_modal() == top, "the highest-priority modal is on top");
    f.frame();
    const auto idle = f.frame();
    expect(!idle.frame_due && !idle.tick.needs_layout, "a settled overlay scene is idle");
}

void test_host_destruction_detaches() {
    Node root(1);
    {
        OverlayHost host(root);
        host.open(spec("temp", OverlayLayer::Overlay, 90));
        host.flush();
        expect(root.children().size() == 1, "the layer is attached while the host lives");
    }
    expect(root.children().empty(), "destroying the host removes its layer nodes");
}

// Issue #253: a scene reused across hosts (capture_frame does) must not keep the first host's
// width/height declarations, which borrow that host's buffers.
// Window-anchored overlays (Drawer, BottomSheet, Toast) are placed inside the host's safe
// viewport, so their default inset handling keeps them clear of bars, IME and gesture zones
// (safe-area-v1.md section 11, issue #301).
void test_placed_overlay_stays_in_the_safe_viewport() {
    Fixture f;
    tessera::hal::WindowMetrics metrics;
    metrics.logical_width = 400;
    metrics.logical_height = 800;
    metrics.dpi_scale = 1.0f;
    metrics.insets = {0, 44, 0, 0};
    metrics.ime_insets = {0, 0, 0, 50};
    f.host->set_window_metrics(metrics);
    OverlaySpec s = spec("sheet", OverlayLayer::Overlay, 70);
    tessera::ui::OverlayPlacement placement;
    placement.anchor = tessera::ui::OverlayAnchor::window();
    placement.side = tessera::ui::OverlaySide::Bottom;
    placement.align = tessera::ui::OverlayAlign::Center;
    s.placement = placement;
    f.host->open_overlay(std::move(s));
    f.frame();
    Node* hit = f.hit(200, 690);
    expect(hit != nullptr && hit->id() == 70,
           "a bottom-anchored overlay sits above the keyboard inset");
    hit = f.hit(200, 750);
    expect(hit != nullptr && hit->id() != 70, "the overlay does not extend into the keyboard band");
    // A second anchor side checks the top inset: a top-anchored overlay starts below the bar.
    OverlaySpec top = spec("popover", OverlayLayer::Overlay, 71, 1);
    tessera::ui::OverlayPlacement top_placement;
    top_placement.anchor = tessera::ui::OverlayAnchor::window();
    top_placement.side = tessera::ui::OverlaySide::Top;
    top_placement.align = tessera::ui::OverlayAlign::Start;
    top.placement = top_placement;
    f.host->open_overlay(std::move(top));
    f.frame();
    hit = f.hit(10, 50);
    expect(hit != nullptr && hit->id() == 71,
           "a top-anchored overlay starts below the status bar inset");
    hit = f.hit(10, 20);
    expect(hit != nullptr && hit->id() != 71,
           "the overlay does not extend into the status bar band");
}

void test_root_reused_after_host() {
    Node root(1);
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    auto has = [&root](std::string_view name) {
        return std::ranges::any_of(root.inline_style(),
                                   [name](const auto& decl) { return decl.name() == name; });
    };
    for (int round = 0; round < 2; ++round) {
        tessera::app::HostConfig config;
        config.width = 300.0f + 10.0f * static_cast<float>(round);
        config.height = 200.0f;
        {
            tessera::app::AppHost host(root, tessera::ui::style::compile_stylesheet(""), loop,
                                       config);
            expect(has("width") && has("height"), "a live host sizes its root");
        }
        expect(!has("width") && !has("height"),
               "a destroyed host leaves no declaration pointing into its buffers");
    }
}

} // namespace

int main() {
    using namespace overlay_test;
    suite = "overlay_host";
    test_lazy_and_frame_boundary();
    test_layer_order_and_hit_testing();
    test_priority_inside_a_layer();
    test_handle_lifetime_and_close_if();
    test_reentrant_open_and_failure();
    test_non_modal_focus_and_restore();
    test_first_focus_policy();
    test_failed_mount_fallback_and_report();
    test_modal_blocks_pointer_and_traps_focus();
    test_modal_semantics();
    test_top_modal_and_idle();
    test_host_destruction_detaches();
    test_placed_overlay_stays_in_the_safe_viewport();
    test_root_reused_after_host();
    if (failures != 0) {
        tessera::testing::err() << "overlay_host: " << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
