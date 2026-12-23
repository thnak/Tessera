// SPDX-License-Identifier: MIT
//
// A hosted custom element in the accessibility tree (issue #1432 slice 4, spec section 10):
// the bridge's `NodeSemantics` source wired into `build_a11y_tree` - role precedence (explicit
// node role > element > schema-implied), name/value/description precedence against author aria,
// presentation skip, truncation counting, focusable+focused states, plain-node stability, and
// the parked (refined) / disabled (seeds) / detached (plain) bridge answers. Local harness
// (a11y_test_helpers.hpp): no tessera_testing link (#454).

#include "a11y_test_helpers.hpp"
#include "custom_element_scene_test_support.hpp"
#include "tessera/element/custom_element.hpp"
#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace {

namespace element = tessera::element;
namespace ui = tessera::ui;
using namespace custom_element_scene_test;
using a11y_test::build;
using a11y_test::child;
using a11y_test::description_of;
using a11y_test::expect;
using a11y_test::name_of;
using a11y_test::Role;
using a11y_test::State;
using a11y_test::StubStyles;
using a11y_test::value_of;
using tessera::ui::a11y::A11ySnapshot;
using tessera::ui::a11y::BuildOptions;
using tessera::ui::a11y::has_state;

// An element double whose announcement is fully scripted by the test: `manifest_semantics`
// sets the seeded defaults, `announce` is written by `on_semantics` verbatim.
class AnnouncingElement final : public element::CustomElement {
public:
    element::SemanticsBuilder announce;
    bool throw_semantics = false;
    bool command_throws = false;

    std::expected<void, tessera::ui::boundary::Error>
    on_attach(element::CustomElementContext&) override {
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_update(const element::CustomElementUpdate&) override {
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D) override {
        return {};
    }

    element::EventResult on_event(const element::ElementEvent&,
                                  element::CustomEventDispatch&) override {
        return element::EventResult::Ignored;
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_render(element::CustomElementRenderContext&) override {
        return {};
    }

    void on_detach() override {}

    void on_semantics(element::SemanticsBuilder& builder) override {
        if (throw_semantics) {
            throw std::runtime_error("semantics boom");
        }
        if (announce.role.empty() && announce.name.empty() && announce.value.empty() &&
            announce.description.empty()) {
            // Unscripted: the base path (manifest seeds survive - the host seeded the builder).
            element::CustomElement::on_semantics(builder);
            return;
        }
        builder = announce;
    }

#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
    bool on_test_command(std::string_view, const element::TestArgs&) override {
        if (command_throws) {
            throw std::runtime_error("command boom");
        }
        return true;
    }
#endif
};

std::vector<AnnouncingElement*> g_announcing_created;

std::unique_ptr<element::CustomElement> make_announcing() {
    auto created = std::make_unique<AnnouncingElement>();
    g_announcing_created.push_back(created.get());
    return created;
}

element::ElementManifest announcing_manifest(const char* id, element::SemanticsBuilder seeds,
                                             bool focusable) {
    element::ElementManifest manifest = gauge_manifest();
    manifest.id = id;
    manifest.semantics = {seeds.role, seeds.name, seeds.value, seeds.description};
    manifest.focusable = focusable;
    return manifest;
}

struct Fixture {
    element::ElementRegistry registry;
    element::ElementManifest manifest =
        announcing_manifest("Gauge", {"image", "Seed gauge", "seed value", "Seeded"}, true);
    element::testing::FakeContext fake{manifest};
    element::ElementSceneHost bridge;

    Fixture() {
        registry.register_element("Gauge", &make_announcing);
        registry.register_element("Meter", &make_announcing);
        g_announcing_created.clear();
    }

    [[nodiscard]] element::FrameInfo frame() {
        return fake.frame();
    }

    [[nodiscard]] AnnouncingElement* last_created() {
        return g_announcing_created.empty() ? nullptr : g_announcing_created.back();
    }

    bool register_on(ui::Node& node, double intensity = 0.5) {
        set_box(node, 120.0f, 80.0f);
        return bridge.register_element(node, registry, manifest, gauge_props(intensity), frame())
            .has_value();
    }

    [[nodiscard]] BuildOptions options() {
        BuildOptions options;
        options.semantics = bridge.a11y_semantics_source();
        return options;
    }
};

const ui::a11y::A11yNode* find_node(const A11ySnapshot& snapshot, ui::NodeId id) {
    for (const auto& node : snapshot.nodes) {
        if (node.id == id) {
            return &node;
        }
    }
    return nullptr;
}

} // namespace

namespace {

bool element_role_wins_over_implied() {
    Fixture fix;
    auto root = std::make_unique<ui::Node>(901);
    root->set_bounds({0, 0, 400, 400});
    ui::Node& element_node = child(*root, 902);
    if (!expect(fix.register_on(element_node), "register ok")) {
        return false;
    }
    AnnouncingElement* created = fix.last_created();
    if (!expect(created != nullptr, "instance created")) {
        return false;
    }
    created->announce = {"slider", "", "", ""};
    StubStyles styles;
    A11ySnapshot snapshot;
    if (!expect(build(*root, styles, snapshot, fix.options()).emitted == 2, "both emitted")) {
        return false;
    }
    const ui::a11y::A11yNode* found = find_node(snapshot, element_node.id());
    // The hook CLEARED the name seed by writing an empty builder wholesale; the builder then
    // derives nothing (no author name exists) and falls back to the node `element_id` - which is
    // empty for an element node, so the snapshot name is empty. Seeds survive only when the hook
    // edits the seeded builder in place (the base-class path, still covered by the bridge suite).
    return expect(found != nullptr && found->role == Role::Slider,
                  "element role beats the CustomElement implied role") &&
           expect(found != nullptr && name_of(*found).empty(),
                  "a hook-cleared name derives nothing (no seed resurrection)");
}

bool explicit_role_beats_element_role() {
    Fixture fix;
    auto root = std::make_unique<ui::Node>(911);
    root->set_bounds({0, 0, 400, 400});
    ui::Node& element_node = child(*root, 912);
    if (!expect(fix.register_on(element_node), "register ok")) {
        return false;
    }
    AnnouncingElement* created = fix.last_created();
    if (!expect(created != nullptr, "instance created")) {
        return false;
    }
    created->announce = {"slider", "", "", ""};
    element_node.set_role("button");
    StubStyles styles;
    A11ySnapshot snapshot;
    if (!expect(build(*root, styles, snapshot, fix.options()).emitted == 2, "both emitted")) {
        return false;
    }
    const ui::a11y::A11yNode* found = find_node(snapshot, element_node.id());
    return expect(found != nullptr && found->role == Role::Button,
                  "explicit node role beats the element role");
}

bool name_value_description_precedence() {
    Fixture fix;
    auto root = std::make_unique<ui::Node>(921);
    root->set_bounds({0, 0, 400, 400});
    ui::Node& element_node = child(*root, 922);
    if (!expect(fix.register_on(element_node), "register ok")) {
        return false;
    }
    AnnouncingElement* created = fix.last_created();
    if (!expect(created != nullptr, "instance created")) {
        return false;
    }
    created->announce = {"slider", "Element name", "42 percent", "Element description"};

    StubStyles styles;
    A11ySnapshot snapshot;
    if (!expect(build(*root, styles, snapshot, fix.options()).emitted == 2,
                "both emitted (element fill)")) {
        return false;
    }
    const ui::a11y::A11yNode* found = find_node(snapshot, element_node.id());
    if (!expect(found != nullptr && found->role == Role::Slider, "element announced slider") ||
        !expect(found != nullptr && name_of(*found) == "Element name", "element name fills") ||
        !expect(found != nullptr && value_of(*found) == "42 percent", "element value fills") ||
        !expect(found != nullptr && description_of(*found) == "Element description",
                "element description fills")) {
        return false;
    }

    // Author aria outranks every element field.
    element_node.set_aria("aria-label", "Author name");
    element_node.set_aria("aria-valuetext", "Author value");
    element_node.set_aria("aria-description", "Author description");
    A11ySnapshot authored;
    if (!expect(build(*root, styles, authored, fix.options()).emitted == 2,
                "both emitted (author wins)")) {
        return false;
    }
    const ui::a11y::A11yNode* authored_node = find_node(authored, element_node.id());
    return expect(authored_node != nullptr && name_of(*authored_node) == "Author name",
                  "aria-label beats the element name") &&
           expect(authored_node != nullptr && value_of(*authored_node) == "Author value",
                  "aria-valuetext beats the element value") &&
           expect(authored_node != nullptr &&
                      description_of(*authored_node) == "Author description",
                  "aria-description beats the element description");
}

bool presentation_element_skipped() {
    Fixture fix;
    auto root = std::make_unique<ui::Node>(931);
    root->set_bounds({0, 0, 400, 400});
    ui::Node& element_node = child(*root, 932);
    if (!expect(fix.register_on(element_node), "register ok")) {
        return false;
    }
    AnnouncingElement* created = fix.last_created();
    if (!expect(created != nullptr, "instance created")) {
        return false;
    }
    created->announce = {"presentation", "Decorative", "", ""};
    StubStyles styles;
    A11ySnapshot snapshot;
    const auto stats = build(*root, styles, snapshot, fix.options());
    return expect(find_node(snapshot, element_node.id()) == nullptr,
                  "presentation element absent from the snapshot") &&
           expect(stats.skipped_decorative == 1, "decorative skip counted");
}

bool truncation_counts_element_text() {
    Fixture fix;
    auto root = std::make_unique<ui::Node>(941);
    root->set_bounds({0, 0, 400, 400});
    ui::Node& element_node = child(*root, 942);
    if (!expect(fix.register_on(element_node), "register ok")) {
        return false;
    }
    AnnouncingElement* created = fix.last_created();
    if (!expect(created != nullptr, "instance created")) {
        return false;
    }
    created->announce = {"img", std::string(200, 'x'), "", ""};
    StubStyles styles;
    A11ySnapshot snapshot;
    const auto stats = build(*root, styles, snapshot, fix.options());
    const ui::a11y::A11yNode* found = find_node(snapshot, element_node.id());
    return expect(found != nullptr && name_of(*found).size() == 127,
                  "name truncated into the fixed array") &&
           expect(stats.truncated_text >= 1, "element truncation counted like author text");
}

bool focusable_focused_states() {
    Fixture fix;
    auto root = std::make_unique<ui::Node>(951);
    root->set_bounds({0, 0, 400, 400});
    ui::Node& element_node = child(*root, 952);
    if (!expect(fix.register_on(element_node), "register ok")) {
        return false;
    }
    expect(element_node.focusable(), "manifest focusable stamped on the node");
    StubStyles styles;
    A11ySnapshot snapshot;
    BuildOptions options = fix.options();
    options.focused_id = element_node.id();
    if (!expect(build(*root, styles, snapshot, options).emitted == 2, "both emitted")) {
        return false;
    }
    const ui::a11y::A11yNode* found = find_node(snapshot, element_node.id());
    return expect(found != nullptr && has_state(found->states, State::Focusable),
                  "focusable element carries Focusable") &&
           expect(found != nullptr && has_state(found->states, State::Focused),
                  "focused element carries Focused");
}

bool parked_disabled_detached_answers() {
    Fixture fix;
    auto root = std::make_unique<ui::Node>(961);
    root->set_bounds({0, 0, 400, 400});
    ui::Node& element_node = child(*root, 962);
    if (!expect(fix.register_on(element_node), "register ok")) {
        return false;
    }
    AnnouncingElement* created = fix.last_created();
    if (!expect(created != nullptr, "instance created")) {
        return false;
    }
    created->announce = {"slider", "Parked name", "", ""};
    StubStyles styles;

    expect(fix.bridge.park(element_node).has_value(), "park ok");
    A11ySnapshot parked_snapshot;
    const auto parked_stats = build(*root, styles, parked_snapshot, fix.options());
    expect(parked_stats.emitted == 2, "parked build emitted");
    const ui::a11y::A11yNode* parked = find_node(parked_snapshot, element_node.id());
    if (!expect(parked != nullptr && parked->role == Role::Slider &&
                    name_of(*parked) == "Parked name",
                "parked element announces its refined semantics")) {
        return false;
    }
    expect(fix.bridge.unpark(element_node).has_value(), "unpark ok");

#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
    created->command_throws = true;
    const auto exploded = fix.bridge.test_command(element_node, "explode", {});
    expect(!exploded.has_value(), "throwing command refused");
#else
    created->throw_semantics = true; // no command hook to disable it through
    element::SemanticsBuilder ignored;
    expect(!fix.bridge.semantics_for(element_node, ignored), "throwing hook reads not-found");
#endif
    A11ySnapshot disabled_snapshot;
    const auto disabled_stats = build(*root, styles, disabled_snapshot, fix.options());
    expect(disabled_stats.emitted == 2, "disabled build emitted");
    const ui::a11y::A11yNode* disabled = find_node(disabled_snapshot, element_node.id());
    if (!expect(disabled != nullptr && disabled->role == Role::Image &&
                    name_of(*disabled) == "Seed gauge",
                "disabled element announces the manifest seeds")) {
        return false;
    }

    expect(fix.bridge.detach(element_node).has_value(), "detach ok");
    A11ySnapshot plain_snapshot;
    const auto plain_stats = build(*root, styles, plain_snapshot, fix.options());
    expect(plain_stats.emitted == 2, "detached build emitted");
    const ui::a11y::A11yNode* plain = find_node(plain_snapshot, element_node.id());
    return expect(plain != nullptr && plain->role != Role::Image,
                  "detached entry derives plainly (no element role)");
}

bool plain_nodes_unaffected() {
    Fixture fix;
    auto root = std::make_unique<ui::Node>(971);
    root->set_bounds({0, 0, 400, 400});
    ui::Node& element_node = child(*root, 972);
    ui::Node& plain = child(*root, 973);
    plain.set_element_kind("Button");
    plain.set_aria("aria-label", "Plain button");
    element_node.set_element_id("element-fallback");
    if (!expect(fix.register_on(element_node), "register ok")) {
        return false;
    }
    StubStyles styles;
    A11ySnapshot snapshot;
    if (!expect(build(*root, styles, snapshot, fix.options()).emitted == 3, "all emitted")) {
        return false;
    }
    const ui::a11y::A11yNode* plain_node = find_node(snapshot, plain.id());
    const ui::a11y::A11yNode* element_as_node = find_node(snapshot, element_node.id());
    return expect(plain_node != nullptr && plain_node->role == Role::Button &&
                      name_of(*plain_node) == "Plain button",
                  "plain node derives exactly as before") &&
           expect(element_as_node != nullptr && name_of(*element_as_node) == "Seed gauge",
                  "hosted element name beats the element_id fallback");
}

} // namespace

int main() {
    using a11y_test::expect;
    if (!element_role_wins_over_implied()) {
        return 1;
    }
    if (!explicit_role_beats_element_role()) {
        return 2;
    }
    if (!name_value_description_precedence()) {
        return 3;
    }
    if (!presentation_element_skipped()) {
        return 4;
    }
    if (!truncation_counts_element_text()) {
        return 5;
    }
    if (!focusable_focused_states()) {
        return 6;
    }
    if (!parked_disabled_detached_answers()) {
        return 7;
    }
    if (!plain_nodes_unaffected()) {
        return 8;
    }
    tessera::testing::out() << "a11y_custom_element: ok\n";
    return 0;
}
