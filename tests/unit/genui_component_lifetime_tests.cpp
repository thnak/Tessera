// SPDX-License-Identifier: MIT
//
// Who outlives whom around the app-facing GenUi component (ADR-122): the scene may be destroyed
// before the component, the component may be replaced by a move assignment, and `on_action` may
// destroy or replace the component it was called from. Also what the component takes from its host
// rather than from the build machine: the package sources of the trusted profile.

#include "tessera/genui/component.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#if defined(TESSERA_GENUI_PACKAGE_DIR) || defined(TESSERA_GENUI_FIXTURES_DIR)
#error "tessera_genui must not hand an app the build machine's source paths"
#endif

namespace {

namespace ui = tessera::ui;
namespace genui = tessera::genui;
namespace eval = tessera::compiler::eval;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void collect_text(const ui::Node& node, std::string& out) {
    if (const auto& paint = node.paint_data(); paint && !paint->text.empty()) {
        out += (out.empty() ? "" : "|") + paint->text;
    }
    for (const auto& child : node.children()) {
        collect_text(*child, out);
    }
}

std::string texts(const ui::Node& node) {
    std::string out;
    collect_text(node, out);
    return out;
}

ui::Node* find_role(ui::Node& node, std::string_view role) {
    if (node.role() == role) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_role(*child, role)) {
            return found;
        }
    }
    return nullptr;
}

// A source with a tessera-ui Card and a Button that reports an action. The state is the model's;
// the host only sees `onAction`.
constexpr std::string_view kCard = R"tsx(import { Card } from "tessera-ui/Card";
import { Button } from "tessera-ui/Button";
export function App() {
  return (
    <Card title="Weekly summary">
      <Button label="Send report" onPress={() => onAction("send", 7)}>
        <Text>Send report</Text>
      </Button>
    </Card>
  );
}
)tsx";

constexpr std::string_view kOther = R"tsx(export function App() {
  return <View><Text>Second source</Text></View>;
}
)tsx";

using Options = genui::GenUi::Options;

Options labelled() {
    Options options;
    options.label = "Generated interface";
    return options;
}

// A source whose one click raises two actions, so a callback that destroys the component leaves one
// undelivered.
constexpr std::string_view kTwoActions = R"tsx(export function App() {
  return (
    <View role="button" onClick={() => { onAction("first", 1); onAction("second", 2); }}>
      <Text>Go</Text>
    </View>
  );
}
)tsx";

bool click(ui::Node& root) {
    ui::Node* button = find_role(root, "button");
    ui::Event event;
    event.type = ui::EventType::Click;
    return button != nullptr && button->run_event_bindings(event) == 1;
}

// The scene is destroyed before the component (locals declared in the wrong order, a window closed
// first): nothing may reach a freed node, and the component can be mounted again with its source.
void test_the_scene_may_die_first() {
    genui::GenUi component(labelled());
    {
        ui::Node root(1);
        component.build(root);
        check(component.set_source(kCard), "the source builds");
        check(component.tree() != nullptr, "the host node is mounted");
    }
    check(component.tree() == nullptr, "the host node is gone with its scene");
    component.update();
    check(component.set_source(kOther), "a source is still accepted without a scene");
    {
        ui::Node root(2);
        component.build(root);
        check(texts(root).find("Second source") != std::string::npos,
              "a new scene shows the current source");
    }
    ui::Node last(3);
    component.build(last);
    check(texts(last).find("Second source") != std::string::npos,
          "an unchanged source is built again for the next scene");
}

// An app may take the host node out of its scene and keep it; the component then dies first.
void test_a_detached_host_node_outlives_the_component() {
    ui::Node root(1);
    auto component = std::make_unique<genui::GenUi>(labelled());
    component->build(root);
    check(component->set_source(kTwoActions), "the source builds");
    const std::unique_ptr<ui::Node> kept = root.remove_child(*component->tree());
    component.reset();
    check(kept != nullptr && texts(*kept) == "Go", "the kept node still shows its tree");
    check(find_role(*kept, "button") != nullptr, "the metadata its tree borrows is still alive");
    const auto aria = kept->aria_attributes();
    check(!aria.empty() && aria.front().value == "Generated interface",
          "the kept host node still has its label");
    check(!click(*kept), "its click binding went with the component");
}

void test_move_assignment_releases_the_replaced_component() {
    ui::UpdateScheduler scheduler;
    ui::Node root(1);
    genui::GenUi component(labelled());
    component.build(root);
    component.attach_scheduler(scheduler);
    check(component.set_source(kCard), "the first component builds");
    check(root.children().size() == 1 && scheduler.attached_count() == 1, "it is mounted");

    component = genui::GenUi(labelled());
    check(root.children().empty(), "the replaced host node left the scene");
    check(scheduler.attached_count() == 0, "the replaced ticket left the scheduler");
    component.build(root);
    component.attach_scheduler(scheduler);
    check(component.set_source(kOther), "the replacement works in its place");
    (void)scheduler.flush();
    check(texts(root) == "Second source", "only the replacement is shown");
}

void test_on_action_may_destroy_the_component() {
    ui::UpdateScheduler scheduler;
    ui::Node root(1);
    std::unique_ptr<genui::GenUi> component;
    int calls = 0;
    Options options = labelled();
    options.on_action = [&](std::string_view, const eval::Value&) {
        ++calls;
        component.reset();
    };
    const auto mount = [&] {
        component = std::make_unique<genui::GenUi>(options);
        component->build(root);
        component->attach_scheduler(scheduler);
        check(component->set_source(kTwoActions), "the source builds");
    };
    mount();
    check(click(root), "the button is clicked");
    (void)scheduler.flush();
    check(component == nullptr && calls == 1, "the first action destroyed the component, and the "
                                              "second was not delivered");
    check(root.children().empty() && scheduler.attached_count() == 0, "nothing is left behind");

    mount();
    calls = 0;
    ui::Node* button = find_role(root, "button");
    check(button != nullptr && component->press(button->automation_id()),
          "press() reports the handler although its action destroyed the component");
    check(component == nullptr && calls == 1 && root.children().empty(), "press() unwinds safely");
}

void test_on_action_may_replace_the_component() {
    ui::UpdateScheduler scheduler;
    ui::Node root(1);
    genui::GenUi component(labelled());
    int calls = 0;
    Options options = labelled();
    options.on_action = [&](std::string_view, const eval::Value&) {
        ++calls;
        component = genui::GenUi(labelled());
        component.build(root);
        check(component.set_source(kOther), "the replacement takes a source at once");
    };
    component = genui::GenUi(options);
    component.build(root);
    component.attach_scheduler(scheduler);
    check(component.set_source(kTwoActions) && click(root), "the button is clicked");
    (void)scheduler.flush();
    check(calls == 1 && texts(root) == "Second source", "the replacement is the one shown");
}

// Package sources come from the host and only the trusted profile reads them.
void test_package_sources_are_the_hosts() {
    constexpr std::string_view kUse = "import { Card } from \"tessera-ui/Card\";\n"
                                      "export function App() { return <Card title=\"Real\" />; }\n";
    const genui::PackageFile card{
        "Card.tsx", "export type CardProps = { title: string };\n"
                    "export function Card({ title }: CardProps) {\n"
                    "  return <View><Text>From the host</Text><Text>{title}</Text></View>;\n}\n"};
    Options options = labelled();
    options.profile = genui::Profile::Trusted;
    genui::GenUi bare(options);
    ui::Node plain(3);
    bare.build(plain);
    check(bare.set_source(kUse) && texts(plain).find("From the host") == std::string::npos,
          "without package sources an import resolves through the compiled registry");

    options.package_sources = {card};
    genui::GenUi trusted(options);
    ui::Node root(1);
    trusted.build(root);
    const bool accepted = trusted.set_source(kUse);
    check(accepted, "the trusted profile lowers the host's package source" +
                        (accepted ? std::string() : ": " + trusted.last_error()->detail));
    check(texts(root) == "From the host|Real", "the host's Card is shown, got " + texts(root));

    options.profile = genui::Profile::Untrusted;
    genui::GenUi untrusted(options);
    ui::Node other(2);
    untrusted.build(other);
    check(untrusted.set_source(kUse), "the untrusted profile uses the registered Card");
    check(texts(other).find("From the host") == std::string::npos,
          "the untrusted profile ignores package sources");
}

} // namespace

int main() {
    test_the_scene_may_die_first();
    test_a_detached_host_node_outlives_the_component();
    test_move_assignment_releases_the_replaced_component();
    test_on_action_may_destroy_the_component();
    test_on_action_may_replace_the_component();
    test_package_sources_are_the_hosts();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "genui component lifetime tests passed\n";
    return 0;
}
