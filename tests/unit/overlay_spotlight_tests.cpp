// SPDX-License-Identifier: MIT
//
// Overlay stable-id anchors and spotlight decorations (issue #1616,
// docs/specs/overlays-and-layers-v1.md section 10): a foreign node referenced by element id, live
// retargeting, the anchor ring, the modal scrim cutout, the missing-anchor fallback and the
// anchor-press dismissal rule, through a real AppHost.

#include "overlay_test_fixture.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/overlay/overlay_binding.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace overlay_test;
using tessera::ui::OverlayAlign;
using tessera::ui::OverlayAnchor;
using tessera::ui::OverlayBinding;
using tessera::ui::OverlayMissingAnchor;
using tessera::ui::OverlayPlacement;
using tessera::ui::OverlaySide;

void place_at(Node& node, float x, float y) {
    node.set_inline_style(tessera::ui::style::PropertyId::Position,
                          tessera::ui::style::inline_keyword_value("absolute"));
    node.set_inline_style(tessera::ui::style::PropertyId::Left,
                          tessera::ui::style::ComputedValue::px(x));
    node.set_inline_style(tessera::ui::style::PropertyId::Top,
                          tessera::ui::style::ComputedValue::px(y));
}

constexpr NodeId kAnchor = 9;
constexpr NodeId kAnchorB = 10;
constexpr NodeId kContent = 20;

bool near(float a, float b) {
    return std::fabs(a - b) < 0.5f;
}

bool rect_near(const tessera::rendering::rhi::Rect& rect, float x, float y, float width,
               float height) {
    return near(rect.x, x) && near(rect.y, y) && near(rect.width, width) &&
           near(rect.height, height);
}

Node& add_anchor(Fixture& f, const char* element_id, NodeId id, float x, float y) {
    Node* base_button = f.root.children()[0]->children()[0].get();
    Node& anchor = base_button->add_child(std::make_unique<Node>(id));
    anchor.set_element_kind("View");
    anchor.set_class_name("box");
    anchor.set_element_id(element_id);
    place_at(anchor, x, y);
    return anchor;
}

OverlayPlacement below_start() {
    OverlayPlacement placement;
    placement.anchor = OverlayAnchor::window();
    placement.side = OverlaySide::Bottom;
    placement.align = OverlayAlign::Start;
    placement.gap = 0.0f;
    return placement;
}

Node* find_class(Node& node, std::string_view name) {
    if (node.class_name() == name) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (Node* found = find_class(*child, name)) {
            return found;
        }
    }
    return nullptr;
}

std::vector<Node*> filter_class(Node& node, std::string_view name) {
    std::vector<Node*> out;
    if (node.class_name() == name) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        for (Node* found : filter_class(*child, name)) {
            out.push_back(found);
        }
    }
    return out;
}

OverlaySpec anchored_spec(const char* id, const char* anchor_id, NodeId box_id,
                          OverlayLayer layer = OverlayLayer::Overlay) {
    OverlaySpec value = spec(id, layer, box_id);
    value.placement = below_start();
    value.anchor_id = anchor_id;
    return value;
}

void test_stable_id_anchor_follows_and_reanchors() {
    Fixture f;
    Node& anchor = add_anchor(f, "save", kAnchor, 0.0f, 0.0f);
    f.frame();
    OverlaySpec value = anchored_spec("tour", "save", kContent, OverlayLayer::Modal);
    value.missing_anchor = OverlayMissingAnchor::Center;
    const auto handle = f.host->open_overlay(std::move(value));
    f.frame();
    Node* content = f.host->overlays().content(handle);
    expect(content != nullptr && near(content->world_bounds().y, 100.0f),
           "an overlay anchors to another component's node by element id");
    if (content == nullptr) {
        return;
    }
    place_at(anchor, 0.0f, 40.0f);
    f.frame();
    f.frame();
    expect(near(content->world_bounds().y, 140.0f), "it follows the target's layout");

    static_cast<void>(anchor.parent()->remove_child(anchor));
    f.frame();
    f.frame();
    expect(f.host->overlays().is_open(handle),
           "anchorFallback=center keeps the entry open when the target is gone");
    expect(rect_near(content->world_bounds(), 150.0f, 350.0f, 100.0f, 100.0f),
           "the callout is centred in the viewport while the target is gone");

    Node& back = add_anchor(f, "save", kAnchor, 0.0f, 0.0f);
    f.frame();
    f.frame();
    expect(f.host->overlays().is_open(handle) && near(content->world_bounds().y, 100.0f),
           "the stable id re-attaches when the target returns");
    static_cast<void>(back);
}

void test_missing_anchor_closes_by_default() {
    Fixture f;
    f.frame();
    const auto handle = f.host->open_overlay(anchored_spec("pop", "nothing", kContent));
    f.frame();
    f.frame();
    expect(!f.host->overlays().is_open(handle) && f.host->overlays().size() == 0,
           "a missing stable-id anchor closes the entry by default");
}

void test_live_retarget_and_binding() {
    Fixture f;
    add_anchor(f, "a", kAnchor, 0.0f, 0.0f);
    add_anchor(f, "b", kAnchorB, 200.0f, 0.0f);
    f.frame();
    const auto handle = f.host->open_overlay(anchored_spec("pop", "a", kContent));
    f.frame();
    Node* content = f.host->overlays().content(handle);
    expect(content != nullptr && near(content->world_bounds().x, 0.0f) &&
               near(content->world_bounds().y, 100.0f),
           "the first stable id places the content");
    expect(f.host->overlays().set_anchor_id(handle, "b"), "set_anchor_id retargets a live entry");
    f.frame();
    f.frame();
    expect(content != nullptr && near(content->world_bounds().x, 200.0f) &&
               near(content->world_bounds().y, 100.0f),
           "the live entry moves to the new stable-id target");
    expect(!f.host->overlays().set_anchor_id({}, "b"), "an unknown handle is a no-op");

    OverlaySpec base;
    base.layer = OverlayLayer::Overlay;
    base.placement = below_start();
    OverlayBinding binding(f.host->overlays(), base);
    binding.set_content([](Node& root) { box(root, kContent); });
    binding.set_anchor_id("a");
    binding.update(true);
    f.frame();
    Node* bound = f.host->overlays().content(binding.handle());
    expect(bound != nullptr && near(bound->world_bounds().x, 0.0f),
           "the binding opens against the stable id");
    binding.set_anchor_id("b");
    binding.update(true);
    f.frame();
    f.frame();
    expect(bound != nullptr && near(bound->world_bounds().x, 200.0f),
           "a stable-id change while open retargets through update()");
    binding.update(false);
    f.frame();
    binding.set_anchor_point(10.0f, 10.0f);
    binding.update(true);
    f.frame();
    f.frame();
    bound = f.host->overlays().content(binding.handle());
    expect(bound != nullptr && near(bound->world_bounds().x, 10.0f) &&
               near(bound->world_bounds().y, 10.0f),
           "a point anchor outranks the stable-id anchor");
}

void test_ring_and_scrim_cutout() {
    Fixture f;
    add_anchor(f, "target", kAnchor, 100.0f, 100.0f);
    f.frame();
    OverlaySpec value = anchored_spec("tour", "target", kContent, OverlayLayer::Modal);
    value.missing_anchor = OverlayMissingAnchor::Center;
    value.spotlight.ring = true;
    value.spotlight.cutout = true;
    value.spotlight.padding = 4.0f;
    value.spotlight.ring_width = 3.0f;
    const auto handle = f.host->open_overlay(std::move(value));
    f.frame();
    f.frame();
    Node* ring = find_class(f.root, "tessera-overlay-ring");
    expect(ring != nullptr && rect_near(ring->world_bounds(), 96.0f, 96.0f, 108.0f, 108.0f),
           "the anchor ring surrounds the target expanded by the padding");
    Node* scrim = find_class(f.root, "tessera-overlay-scrim");
    std::vector<Node*> strips = filter_class(f.root, "tessera-overlay-scrim-strip");
    expect(scrim != nullptr && strips.size() == 4, "the cutout scrim has four strips");
    if (strips.size() == 4) {
        expect(rect_near(strips[0]->world_bounds(), 0.0f, 0.0f, 400.0f, 96.0f) &&
                   rect_near(strips[1]->world_bounds(), 0.0f, 204.0f, 400.0f, 596.0f) &&
                   rect_near(strips[2]->world_bounds(), 0.0f, 96.0f, 96.0f, 108.0f) &&
                   rect_near(strips[3]->world_bounds(), 204.0f, 96.0f, 196.0f, 108.0f),
               "the four strips leave a hole at the target");
    }
    Node* hit = f.hit(150.0f, 150.0f);
    expect(hit != nullptr && hit->class_name() == "tessera-overlay-scrim",
           "the cutout hole still blocks the pointer over the base content");

    const auto relayout = [&](std::string_view left, std::string_view top) {
        Node* base_button = f.root.children()[0]->children()[0].get();
        for (const auto& child : base_button->children()) {
            if (child->element_id() == "target") {
                (void)left;
                (void)top;
                place_at(*child, 120.0f, 140.0f);
            }
        }
        f.frame();
        f.frame();
    };
    relayout("120px", "140px");
    ring = find_class(f.root, "tessera-overlay-ring");
    strips = filter_class(f.root, "tessera-overlay-scrim-strip");
    expect(ring != nullptr && rect_near(ring->world_bounds(), 116.0f, 136.0f, 108.0f, 108.0f),
           "the ring follows the moved target");
    expect(strips.size() == 4 && rect_near(strips[0]->world_bounds(), 0.0f, 0.0f, 400.0f, 136.0f) &&
               rect_near(strips[2]->world_bounds(), 0.0f, 136.0f, 116.0f, 108.0f),
           "the cutout follows the moved target");

    Node* anchor = nullptr;
    Node* base_button = f.root.children()[0]->children()[0].get();
    for (const auto& child : base_button->children()) {
        if (child->element_id() == "target") {
            anchor = child.get();
        }
    }
    if (anchor != nullptr) {
        static_cast<void>(anchor->parent()->remove_child(*anchor));
    }
    f.frame();
    f.frame();
    ring = find_class(f.root, "tessera-overlay-ring");
    strips = filter_class(f.root, "tessera-overlay-scrim-strip");
    Node* content = f.host->overlays().content(handle);
    expect(f.host->overlays().is_open(handle) && content != nullptr &&
               rect_near(content->world_bounds(), 150.0f, 350.0f, 100.0f, 100.0f),
           "the missing target centres the callout and keeps the entry open");
    expect(ring != nullptr && ring->world_bounds().width == 0.0f && strips.size() == 4 &&
               rect_near(strips[0]->world_bounds(), 0.0f, 0.0f, 400.0f, 800.0f),
           "the ring hides and the scrim becomes full-window without a target");
}

void test_cutout_without_anchor_is_full_scrim() {
    Fixture f;
    f.frame();
    OverlaySpec value = spec("dim", OverlayLayer::Modal, kContent);
    value.spotlight.ring = true;
    value.spotlight.cutout = true;
    const auto handle = f.host->open_overlay(std::move(value));
    f.frame();
    f.frame();
    Node* ring = find_class(f.root, "tessera-overlay-ring");
    std::vector<Node*> strips = filter_class(f.root, "tessera-overlay-scrim-strip");
    expect(f.host->overlays().is_open(handle) && ring != nullptr &&
               ring->world_bounds().width == 0.0f,
           "an anchorless overlay keeps its ring hidden");
    expect(strips.size() == 4, "the anchorless cutout scrim has four strips");
    if (strips.size() == 4) {
        expect(rect_near(strips[0]->world_bounds(), 0.0f, 0.0f, 400.0f, 800.0f),
               "the anchorless cutout's first strip covers the window");
    }
}

void test_anchor_press_does_not_dismiss() {
    Fixture f;
    add_anchor(f, "trigger", kAnchor, 0.0f, 0.0f);
    f.frame();
    OverlaySpec value = anchored_spec("pop", "trigger", kContent);
    value.dismiss_on_outside = true;
    const auto handle = f.host->open_overlay(std::move(value));
    f.frame();
    expect(f.host->overlays().handle_pointer_down(50.0f, 50.0f) == 0,
           "a press on the stable-id anchor does not dismiss its overlay");
    expect(f.host->overlays().is_open(handle), "the overlay stays open");
    expect(f.host->overlays().handle_pointer_down(300.0f, 700.0f) == 1,
           "a press outside dismisses it");
    expect(!f.host->overlays().is_open(handle), "and the entry closes");
}

} // namespace

int main() {
    test_stable_id_anchor_follows_and_reanchors();
    test_missing_anchor_closes_by_default();
    test_live_retarget_and_binding();
    test_ring_and_scrim_cutout();
    test_cutout_without_anchor_is_full_scrim();
    test_anchor_press_does_not_dismiss();
    return failures == 0 ? 0 : 1;
}
