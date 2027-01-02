// SPDX-License-Identifier: MIT

// ADR-139 / element-transitions-v1 sections 4, 6: shared-element capture, pairing and policy.

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/shared_element.hpp"
#include "tessera/ui/animation/style_bridge.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <cmath>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

using namespace tessera::ui::animation;
using tessera::rendering::rhi::Mat3;
using tessera::ui::ElementKind;
using tessera::ui::Node;
using tessera::ui::NodeId;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool near(float lhs, float rhs, float eps = 0.01f) {
    return std::abs(lhs - rhs) <= eps;
}

bool near_rect(const SharedElementRect& rect, float x, float y, float w, float h,
               float eps = 0.01f) {
    return near(rect.x, x, eps) && near(rect.y, y, eps) && near(rect.width, w, eps) &&
           near(rect.height, h, eps);
}

SharedElementRect rect(float x, float y, float w, float h) {
    return SharedElementRect{x, y, w, h};
}

Node& add(Node& parent, NodeId id, float x, float y, float w, float h) {
    Node& node = parent.add_child(std::make_unique<Node>(id));
    node.set_bounds({x, y, w, h});
    return node;
}

void name_node(Node& node, const char* name) {
    node.set_inline_style_text("view-transition-name", name);
}

struct DiagnosticLog {
    std::vector<std::pair<std::string, std::string>> events;
    static void emit(void* context, std::string_view code, std::string_view name) {
        static_cast<DiagnosticLog*>(context)->events.emplace_back(std::string(code),
                                                                  std::string(name));
    }
    SharedElementDiagnosticSink sink() {
        SharedElementDiagnosticSink out;
        out.context = this;
        out.emit = &emit;
        return out;
    }
    std::size_t count(std::string_view code, std::string_view name) const {
        std::size_t total = 0;
        for (const auto& [event_code, event_name] : events) {
            if (event_code == code && event_name == name) {
                ++total;
            }
        }
        return total;
    }
};

void test_parse_and_fit_rect() {
    check(parse_shared_element_fit("Auto") == SharedElementFit::Auto, "fit auto parses");
    check(parse_shared_element_fit(" fill ") == SharedElementFit::Fill, "fit fill trims");
    check(parse_shared_element_fit("cover") == SharedElementFit::Cover, "fit cover parses");
    check(parse_shared_element_fit("contain") == SharedElementFit::Contain, "fit contain parses");
    check(!parse_shared_element_fit("stretch"), "fit rejects unknown");
    check(shared_element_fit_name(SharedElementFit::Contain) == "contain", "fit name");
    check(parse_shared_element_clip("common-ancestor") == SharedElementClip::CommonAncestor,
          "clip common-ancestor parses");
    check(parse_shared_element_clip("none") == SharedElementClip::None, "clip none parses");
    check(!parse_shared_element_clip("window"), "clip rejects unknown");
    check(shared_element_clip_name(SharedElementClip::CommonAncestor) == "common-ancestor",
          "clip name");

    // Box 200x100, snapshot 100x100: fill stretches, cover crops vertically, contain letterboxes.
    const SharedElementRect box = rect(10, 20, 200, 100);
    const SharedElementRect snapshot = rect(0, 0, 100, 100);
    check(shared_element_fit_rect(box, snapshot, SharedElementFit::Fill) == box, "fill is box");
    check(near_rect(shared_element_fit_rect(box, snapshot, SharedElementFit::Cover), 10, -30, 200,
                    200),
          "cover preserves aspect and crops");
    check(near_rect(shared_element_fit_rect(box, snapshot, SharedElementFit::Contain), 60, 20, 100,
                    100),
          "contain preserves aspect and centers");
    check(shared_element_fit_rect(rect(0, 0, 0, 10), snapshot, SharedElementFit::Cover) ==
              rect(0, 0, 0, 10),
          "an empty box is returned unchanged");
}

void test_capture_rectangles_and_rules() {
    Node root(1);
    root.set_bounds({0, 0, 400, 600});
    Node& scroller = add(root, 2, 10, 20, 380, 300);
    scroller.set_scrollable_y(true);
    scroller.set_content_size(380, 800);
    scroller.set_scroll_offset(0, 30);
    Node& card = add(scroller, 3, 5, 10, 100, 60);
    name_node(card, "card");
    card.set_inline_style_text("view-transition-fit", "contain");
    card.set_inline_style_text("view-transition-clip", "common-ancestor");

    Node& photo = add(scroller, 4, 120, 40, 80, 40);
    photo.set_element_kind(ElementKind::Image);
    name_node(photo, "photo"); // fit auto -> cover for Image

    Node& transformed = add(scroller, 5, 0, 0, 10, 10);
    transformed.set_transform(Mat3::scale(2.0f, 3.0f));
    name_node(transformed, "scaled");

    Node& hidden = add(scroller, 6, 0, 0, 50, 50);
    hidden.set_visible(false);
    name_node(hidden, "hidden");

    Node& zero = add(scroller, 7, 0, 0, 0, 0);
    name_node(zero, "zero");

    Node& offscreen = add(scroller, 8, 1000, 1000, 30, 30);
    name_node(offscreen, "offscreen");

    Node& reserved = add(scroller, 9, 0, 0, 20, 20);
    name_node(reserved, "root");
    Node& none = add(scroller, 10, 0, 0, 20, 20);
    name_node(none, "none");

    const SharedElementSnapshot snapshot =
        capture_shared_elements(root, {}, SharedElementCaptureOptions{400.0f, 600.0f});
    check(snapshot.elements.size() == 3, "only rendered, visible, in-window named nodes captured");
    if (snapshot.elements.size() != 3) {
        return;
    }
    const SharedElementCapture& first = snapshot.elements[0];
    check(first.name == "card" && first.node_id == 3, "card captured with its node id");
    // 10 (scroller x) + 5, 20 (scroller y) + 10 - 30 (scroll offset), 100x60.
    check(near_rect(first.rect, 15, 0, 100, 60), "ancestor scroll offset is in the rectangle");
    check(first.fit == SharedElementFit::Contain, "explicit fit is read");
    check(first.clip == SharedElementClip::CommonAncestor, "explicit clip is read");
    check(first.ancestors.size() == 2, "ancestor chain is root and scroller");
    check(first.ancestors[0].node_id == 1 && first.ancestors[1].node_id == 2,
          "ancestor ids in root-first order");
    check(near_rect(first.ancestors[1].rect, 10, 20, 380, 300), "ancestor rectangles recorded");
    check(first.paint_order == 0, "paint order starts at zero");

    const SharedElementCapture& image = snapshot.elements[1];
    check(image.name == "photo" && image.image, "image capture marks the element kind");
    check(image.fit == SharedElementFit::Cover, "auto fit resolves to cover for Image");
    check(near_rect(image.rect, 130, 30, 80, 40), "photo rectangle includes scroll");

    const SharedElementCapture& scaled = snapshot.elements[2];
    check(scaled.name == "scaled", "scaled node captured");
    check(near_rect(scaled.rect, 10, -10, 20, 30),
          "ancestor transform scales and scrolls the rectangle");
    check(scaled.fit == SharedElementFit::Fill, "auto fit resolves to fill for a non-image");

    // The style source path resolves through computed styles (including var()).
    const tessera::ui::style::CompiledStyleSheet sheet = tessera::ui::style::compile_stylesheet(
        ".named { --vt-card: styled-card; view-transition-name: var(--vt-card); "
        "view-transition-fit: cover; view-transition-clip: common-ancestor; }");
    check(sheet.diagnostics().empty(), "view-transition stylesheet compiles clean");
    Node styled_root(20);
    styled_root.set_bounds({0, 0, 300, 300});
    Node& styled = add(styled_root, 21, 10, 10, 40, 40);
    styled.set_class_name("named");
    tessera::ui::style::SceneStyleTree tree(styled_root);
    std::unordered_map<NodeId, tessera::ui::style::ComputedStyle> computed;
    const tessera::ui::style::StyleNode* view = tree.view(styled);
    check(view != nullptr, "styled node has a style view");
    if (view != nullptr) {
        computed.emplace(21, sheet.compute(*view, nullptr));
    }
    SharedElementStyleSource source;
    source.context = &computed;
    source.resolve = [](void* context,
                        const Node& node) -> const tessera::ui::style::ComputedStyle& {
        return static_cast<std::unordered_map<NodeId, tessera::ui::style::ComputedStyle>*>(context)
            ->at(node.id());
    };
    Node& unnamed = add(styled_root, 22, 0, 0, 20, 20);
    (void)unnamed;
    // The root and unnamed node match no rule; give them an empty style so the callback has an
    // entry for every node in the walk.
    computed.emplace(20, tessera::ui::style::ComputedStyle{});
    computed.emplace(22, tessera::ui::style::ComputedStyle{});
    const SharedElementSnapshot styled_snapshot =
        capture_shared_elements(styled_root, source, SharedElementCaptureOptions{300.0f, 300.0f});
    check(styled_snapshot.elements.size() == 1 && styled_snapshot.elements[0].name == "styled-card",
          "computed style view-transition-name resolves through var()");
    if (!styled_snapshot.elements.empty()) {
        check(styled_snapshot.elements[0].fit == SharedElementFit::Cover &&
                  styled_snapshot.elements[0].clip == SharedElementClip::CommonAncestor,
              "computed fit and clip are read");
    }
}

SharedElementCapture captured(std::string name, std::uint64_t id, float x, float y, float w,
                              float h, int order, SharedElementFit fit = SharedElementFit::Fill,
                              SharedElementClip clip = SharedElementClip::None,
                              std::vector<SharedElementAncestor> ancestors = {}) {
    SharedElementCapture capture;
    capture.name = std::move(name);
    capture.node_id = id;
    capture.rect = rect(x, y, w, h);
    capture.fit = fit;
    capture.clip = clip;
    capture.paint_order = order;
    capture.ancestors = std::move(ancestors);
    return capture;
}

void test_pairing_duplicates_and_budget() {
    SharedElementSnapshot old_snapshot;
    old_snapshot.elements.push_back(captured("card", 10, 0, 0, 100, 100, 0));
    old_snapshot.elements.push_back(captured("oldonly", 11, 10, 10, 50, 50, 1));
    old_snapshot.elements.push_back(captured("dup", 12, 0, 0, 20, 20, 2));
    old_snapshot.elements.push_back(captured("dup", 13, 20, 0, 20, 20, 3));

    SharedElementSnapshot new_snapshot;
    new_snapshot.elements.push_back(captured("newonly", 20, 50, 50, 60, 30, 0));
    new_snapshot.elements.push_back(captured("card", 21, 100, 40, 200, 120, 1));

    DiagnosticLog log;
    SharedElementPairOptions options;
    options.max_shared_elements = 8;
    options.window_width = 400;
    options.window_height = 600;
    options.diagnostics = log.sink();
    const SharedElementPlan plan = pair_shared_elements(old_snapshot, new_snapshot, options);
    check(plan.duplicates == 1, "one duplicated name counted");
    check(log.events.size() == 1 && log.events[0].first == "TESSERA_VT_DUPLICATE_NAME" &&
              log.events[0].second == "dup",
          "duplicate emits TESSERA_VT_DUPLICATE_NAME with the name");
    check(plan.find("dup") == nullptr, "neither duplicate takes part");
    check(plan.paired == 1 && plan.only_old == 1 && plan.only_new == 1, "group counts");
    check(plan.groups.size() == 3, "three groups admitted");
    if (plan.groups.size() == 3) {
        // New UI paint order first: newonly (0), card (1), then only-old oldonly.
        check(plan.groups[0].name == "newonly" && !plan.groups[0].has_old &&
                  plan.groups[0].has_new && plan.groups[0].order == 0,
              "only-new first by new paint order");
        check(plan.groups[1].name == "card" && plan.groups[1].has_old && plan.groups[1].has_new &&
                  plan.groups[1].order == 1,
              "paired group follows new paint order");
        check(plan.groups[2].name == "oldonly" && plan.groups[2].has_old &&
                  !plan.groups[2].has_new && plan.groups[2].order == 2,
              "only-old follows in old paint order");
    }

    // Budget: two names admitted, the rest are treated as unnamed with diagnostics.
    DiagnosticLog budget_log;
    SharedElementPairOptions budget;
    budget.max_shared_elements = 2;
    budget.diagnostics = budget_log.sink();
    const SharedElementPlan limited = pair_shared_elements(old_snapshot, new_snapshot, budget);
    check(limited.groups.size() == 2 && limited.over_budget == 1, "budget admits two, drops one");
    check(limited.find("card") != nullptr && limited.find("oldonly") == nullptr,
          "admission follows paint order");
    check(budget_log.count("TESSERA_VT_NAME_BUDGET", "oldonly") == 1,
          "over-budget name emits TESSERA_VT_NAME_BUDGET");

    // A name duplicated in both snapshots is reported per snapshot and excluded from both.
    SharedElementSnapshot old_dup;
    old_dup.elements.push_back(captured("both", 30, 0, 0, 10, 10, 0));
    old_dup.elements.push_back(captured("both", 31, 0, 0, 10, 10, 1));
    SharedElementSnapshot new_dup;
    new_dup.elements.push_back(captured("both", 32, 0, 0, 10, 10, 0));
    new_dup.elements.push_back(captured("both", 33, 0, 0, 10, 10, 1));
    DiagnosticLog both_log;
    SharedElementPairOptions both_options;
    both_options.diagnostics = both_log.sink();
    const SharedElementPlan both_plan = pair_shared_elements(old_dup, new_dup, both_options);
    check(both_plan.groups.empty() && both_plan.duplicates == 2, "both sides duplicated");
    check(both_log.count("TESSERA_VT_DUPLICATE_NAME", "both") == 2,
          "duplicate reported once per snapshot");

    // max_shared_elements = 0 disables sharing.
    DiagnosticLog zero_log;
    SharedElementPairOptions zero;
    zero.max_shared_elements = 0;
    zero.diagnostics = zero_log.sink();
    const SharedElementPlan none = pair_shared_elements(old_snapshot, new_snapshot, zero);
    check(none.groups.empty() && none.over_budget == 3 &&
              zero_log.count("TESSERA_VT_NAME_BUDGET", "card") == 1 &&
              zero_log.count("TESSERA_VT_NAME_BUDGET", "oldonly") == 1 &&
              zero_log.count("TESSERA_VT_NAME_BUDGET", "newonly") == 1,
          "zero budget drops every name with a diagnostic");
}

void test_clip_common_ancestor() {
    std::vector<SharedElementAncestor> old_ancestors = {{1, rect(0, 0, 400, 600)},
                                                        {2, rect(10, 20, 380, 300)}};
    std::vector<SharedElementAncestor> new_ancestors = {
        {1, rect(0, 0, 400, 600)}, {99, rect(5, 5, 100, 100)}, {2, rect(20, 30, 350, 280)}};
    SharedElementSnapshot old_snapshot;
    old_snapshot.elements.push_back(captured("card", 10, 0, 0, 100, 100, 0, SharedElementFit::Fill,
                                             SharedElementClip::CommonAncestor, old_ancestors));
    SharedElementSnapshot new_snapshot;
    new_snapshot.elements.push_back(captured("card", 11, 50, 50, 120, 80, 0, SharedElementFit::Fill,
                                             SharedElementClip::CommonAncestor, new_ancestors));
    SharedElementPairOptions options;
    options.window_width = 320;
    options.window_height = 240;
    const SharedElementPlan plan = pair_shared_elements(old_snapshot, new_snapshot, options);
    check(plan.groups.size() == 1, "one clipped group");
    if (plan.groups.size() == 1) {
        const SharedElementGroup& group = plan.groups[0];
        check(group.clip == SharedElementClip::CommonAncestor && group.has_clip_rect,
              "clip marked present");
        check(near_rect(group.clip_rect, 20, 30, 350, 280),
              "nearest common ancestor uses the new rectangle (allowing an inserted ancestor)");
    }

    // No common ancestor (only one side present) falls back to the window.
    SharedElementSnapshot only_old;
    only_old.elements.push_back(captured("solo", 10, 0, 0, 50, 50, 0, SharedElementFit::Fill,
                                         SharedElementClip::CommonAncestor, old_ancestors));
    SharedElementSnapshot empty;
    const SharedElementPlan fallback = pair_shared_elements(only_old, empty, options);
    check(fallback.groups.size() == 1 && fallback.groups[0].has_clip_rect &&
              near_rect(fallback.groups[0].clip_rect, 0, 0, 320, 240),
          "no common ancestor clips to the window");

    // clip: none has no clip rectangle.
    SharedElementSnapshot plain;
    plain.elements.push_back(captured("plain", 1, 0, 0, 10, 10, 0));
    const SharedElementPlan unclipped = pair_shared_elements(plain, plain, options);
    check(unclipped.groups.size() == 1 && !unclipped.groups[0].has_clip_rect,
          "clip none records no clip rectangle");
}

void test_sampling_motion_fit_reduced_motion_and_low_power() {
    SharedElementSnapshot old_snapshot;
    old_snapshot.elements.push_back(
        captured("card", 10, 0, 0, 100, 50, 0, SharedElementFit::Contain));
    old_snapshot.elements.push_back(captured("gone", 11, 20, 20, 40, 40, 1));
    SharedElementSnapshot new_snapshot;
    new_snapshot.elements.push_back(
        captured("card", 21, 100, 50, 200, 100, 0, SharedElementFit::Cover));
    new_snapshot.elements.push_back(captured("added", 22, 30, 30, 60, 30, 1));
    const SharedElementPlan plan = pair_shared_elements(old_snapshot, new_snapshot);

    const SharedElementSample start =
        sample_shared_elements(plan, SharedElementSampleOptions{0.0f});
    const SharedElementSample mid = sample_shared_elements(plan, SharedElementSampleOptions{0.5f});
    const SharedElementSample end = sample_shared_elements(plan, SharedElementSampleOptions{1.0f});
    check(start.present && mid.present && end.present, "sample present while groups exist");
    check(mid.groups.size() == 3, "all three groups sampled");
    if (mid.groups.size() == 3) {
        const SharedElementGroupSample& card = mid.groups[0];
        check(card.name == "card", "group order preserved");
        check(near_rect(card.box, 50, 25, 150, 75), "group box lerps between rectangles");
        check(near(card.old_opacity, 0.5f) && near(card.new_opacity, 0.5f),
              "old and new cross-fade at half progress");
        check(card.draw_old && card.draw_new, "both images drawn");
        check(card.old_fit == SharedElementFit::Contain && card.new_fit == SharedElementFit::Cover,
              "per-side fit carries into the sample");
        // old contained in 150x75 box with snapshot 100x50 -> scale min(1.5,1.5)=1.5 -> 150x75
        check(near_rect(card.old_destination, 50, 25, 150, 75),
              "contain destination fills the box when aspects match");
        // new cover with snapshot 200x100 -> same aspect 2:1 -> fills box.
        check(near_rect(card.new_destination, 50, 25, 150, 75),
              "cover destination fills a matching aspect box");

        const SharedElementGroupSample& added = mid.groups[1];
        check(added.name == "added" && !added.draw_old && added.draw_new,
              "only-new draws the new image");
        check(near_rect(added.box, 30, 30, 60, 30) && near(added.new_opacity, 0.5f),
              "only-new stays at its rectangle and fades in");
        const SharedElementGroupSample& gone = mid.groups[2];
        check(gone.name == "gone" && gone.draw_old && !gone.draw_new,
              "only-old draws the old image");
        check(near_rect(gone.box, 20, 20, 40, 40) && near(gone.old_opacity, 0.5f),
              "only-old stays at its rectangle and fades");
    }
    if (start.groups.size() == 3) {
        check(near(start.groups[0].old_opacity, 1.0f) && near(start.groups[0].new_opacity, 0.0f),
              "progress 0 shows the old image");
        check(near(end.groups[0].old_opacity, 0.0f) && near(end.groups[0].new_opacity, 1.0f),
              "progress 1 shows the new image");
    }

    // Reduced motion: groups do not move; a paired/only-new group sits at the new rectangle and
    // cross-fades in place.
    SharedElementSampleOptions reduced;
    reduced.progress = 0.25f;
    reduced.reduced_motion = true;
    const SharedElementSample still = sample_shared_elements(plan, reduced);
    if (still.groups.size() == 3) {
        check(still.groups[0].in_place && near_rect(still.groups[0].box, 100, 50, 200, 100),
              "reduced motion holds the new rectangle");
        check(near(still.groups[0].old_opacity, 0.75f) && near(still.groups[0].new_opacity, 0.25f),
              "reduced motion still cross-fades");
        check(still.groups[2].in_place && near_rect(still.groups[2].box, 20, 20, 40, 40),
              "only-old reduced motion stays at the old rectangle");
    }

    // Low power ignores names entirely.
    SharedElementSampleOptions low;
    low.progress = 0.5f;
    low.low_power = true;
    const SharedElementSample ignored = sample_shared_elements(plan, low);
    check(!ignored.present && ignored.groups.empty(), "low power drops every group");

    // Reusing an output keeps its storage across samples (no per-frame allocation).
    SharedElementSample retained;
    sample_shared_elements_into(plan, SharedElementSampleOptions{0.0f}, retained);
    const auto* data = retained.groups.data();
    const std::size_t capacity = retained.groups.capacity();
    sample_shared_elements_into(plan, SharedElementSampleOptions{0.5f}, retained);
    check(retained.groups.data() == data && retained.groups.capacity() == capacity,
          "sampling into a retained result reuses the vector allocation");

    // A name past the small-string threshold keeps its heap buffer on later samples too.
    SharedElementSnapshot long_old;
    long_old.elements.push_back(captured("a-very-long-shared-element-name", 1, 0, 0, 10, 10, 0));
    SharedElementSnapshot long_new;
    long_new.elements.push_back(captured("a-very-long-shared-element-name", 2, 5, 5, 20, 20, 0));
    const SharedElementPlan long_plan = pair_shared_elements(long_old, long_new);
    SharedElementSample long_sample;
    sample_shared_elements_into(long_plan, SharedElementSampleOptions{0.0f}, long_sample);
    const char* name_data =
        long_sample.groups.empty() ? nullptr : long_sample.groups[0].name.data();
    const std::size_t name_capacity =
        long_sample.groups.empty() ? 0 : long_sample.groups[0].name.capacity();
    sample_shared_elements_into(long_plan, SharedElementSampleOptions{0.5f}, long_sample);
    check(!long_sample.groups.empty() && long_sample.groups[0].name.data() == name_data &&
              long_sample.groups[0].name.capacity() == name_capacity,
          "a long group name reuses its string storage across samples");
}

} // namespace

// A raised bar is composed after the later sibling that moves under it.
void test_capture_follows_z_order() {
    Node root{1};
    root.set_bounds({0, 0, 400, 600});
    Node& bar = add(root, 2, 0, 0, 400, 50);
    name_node(bar, "bar");
    bar.set_z_index(10);
    Node& scene = add(root, 3, 0, 50, 400, 200);
    name_node(scene, "scene");

    const SharedElementSnapshot snapshot =
        capture_shared_elements(root, {}, SharedElementCaptureOptions{400.0f, 600.0f});
    check(snapshot.elements.size() == 2 && snapshot.elements[0].name == "scene" &&
              snapshot.elements[1].name == "bar" && snapshot.elements[1].paint_order == 1,
          "paint order honours z-index");
}

int main() {
    test_capture_follows_z_order();
    test_parse_and_fit_rect();
    test_capture_rectangles_and_rules();
    test_pairing_duplicates_and_budget();
    test_clip_common_ancestor();
    test_sampling_motion_fit_reduced_motion_and_low_power();
    if (failures != 0) {
        tessera::testing::err() << "shared_element: " << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
