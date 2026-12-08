// SPDX-License-Identifier: MIT
//
// OverlayBinding (docs/design/overlay-lowering.md, issues #1048 and #1059) through a real AppHost:
// the `open` prop opens and closes the entry on edges, the content is the owner's builder, the
// anchor is a node id, and a host dismissal reaches the owner without the binding reopening.

#include "overlay_test_fixture.hpp"
#include "tessera/ui/overlay/overlay_binding.hpp"

namespace {

using namespace overlay_test;
using tessera::ui::OverlayAnchor;
using tessera::ui::OverlayBinding;
using tessera::ui::OverlayDismissReason;
using tessera::ui::OverlayPlacement;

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

} // namespace

int main() {
    suite = "overlay_binding";
    test_open_prop_edges();
    test_anchor_and_layer();
    test_dismissal_reaches_owner();
    test_destruction_closes();
    test_unmount_hook_returns_the_content();
    test_reactive_options();
    if (failures != 0) {
        std::cerr << "overlay_binding: " << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
