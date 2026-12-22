// SPDX-License-Identifier: MIT
//
// The app-facing GenUi component (ADR-122, issue #1566): model-written TSX is compiled and
// evaluated in process and mounted as a live subtree under a `TestApp`, with no generated C++.
// The source renders a `tessera-ui` component, a rejected source and a denied component keep the
// previous tree, every named budget refuses by code, `onAction` reaches the host with its payload
// through the real input router, and a static GenUi idles at zero presents.

#include "tessera/genui/component.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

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

struct Fixture : tessera::testing::TestApp {
    Options options;
    std::unique_ptr<genui::GenUi> genui;

    Fixture() {
        options.label = "Generated interface";
    }

    void build_scene() override {
        genui = std::make_unique<genui::GenUi>(options);
        mount(*genui);
    }
};

void test_source_renders_a_tessera_ui_subtree() {
    Fixture app;
    app.build();
    check(app.genui != nullptr, "the GenUi mounted");
    if (app.genui == nullptr) {
        return;
    }
    const bool accepted = app.genui->set_source(kCard);
    check(accepted, "the card source is accepted");
    if (!accepted) {
        tessera::testing::err() << "  " << app.genui->last_error()->code << ": "
                                << app.genui->last_error()->detail << "\n";
        return;
    }
    app.settle_frame();
    check(app.genui->built(), "the sandbox produced a tree");
    const std::string shown = texts(app.root());
    check(shown.find("Weekly summary") != std::string::npos,
          "the Card's title is in the app's scene");
    check(shown.find("Send report") != std::string::npos,
          "the Button's label is in the app's scene");
    check(app.genui->tree() != nullptr, "the host node is mounted");
    // The label requirement is an accessible group with a polite live region.
    const ui::Node& host = *app.genui->tree();
    check(host.role() == "group", "the host node is an accessible group");
    bool labelled = false;
    bool live = false;
    for (const ui::AriaAttribute& attribute : host.aria_attributes()) {
        labelled = labelled ||
                   (attribute.name == "aria-label" && attribute.value == "Generated interface");
        live = live || (attribute.name == "aria-live" && attribute.value == "polite");
    }
    check(labelled, "the host group carries the required label");
    check(live, "updates are a polite live region");
}

void test_a_label_is_required() {
    Fixture app;
    app.options.label.clear();
    app.build();
    check(!app.genui->set_source(kOther), "a GenUi without a label refuses a source");
    check(app.genui->last_error()->code == "GENUI_LABEL",
          "the missing label is named GENUI_LABEL, got " + app.genui->last_error()->code);
}

void test_a_bad_source_keeps_the_previous_tree() {
    Fixture app;
    app.build();
    check(app.genui->set_source(kCard), "the first source builds");
    app.settle_frame();
    const std::string before = texts(app.root());
    const std::size_t revision = app.genui->revision();
    check(!app.genui->set_source("export function App() { return <View>; }"),
          "an unterminated element is rejected");
    check(app.genui->last_error().has_value(), "the rejection is a diagnostic");
    check(app.genui->last_error()->code.starts_with("GENUI_"),
          "the diagnostic is a named GENUI_ code");
    check(app.genui->revision() == revision, "a rejected source does not advance the revision");
    app.settle_frame();
    check(texts(app.root()) == before, "the previous tree is still shown");
}

void test_the_allow_list_denies_a_component() {
    constexpr std::string_view kCardOnly =
        "import { Card } from \"tessera-ui/Card\";\n"
        "export function App() { return <Card title=\"Allowed\"><Text>Allowed body</Text></Card>; "
        "}\n";
    Fixture app;
    app.options.allow_components = {"Card"};
    app.build();
    check(app.genui->set_source(kCardOnly), "the card is on the allow list");
    app.settle_frame();
    const std::string before = texts(app.root());
    check(app.genui->set_source(kOther), "a source with no package component is accepted");
    check(!app.genui->set_source(kCard), "the Button is not on the allow list");
    check(app.genui->last_error()->code == "GENUI_COMPONENT_DENIED",
          "the deny is named GENUI_COMPONENT_DENIED, got " + app.genui->last_error()->code);
    app.settle_frame();
    check(texts(app.root()).find("Second source") != std::string::npos,
          "the previous (allowed) tree is still shown");
    check(texts(app.root()) != before, "the allowed replacement was applied first");
}

void test_an_unregistered_component_is_refused() {
    // With no host allow list, the registry itself is the untrusted profile's allow list.
    Fixture app;
    app.build();
    check(!app.genui->set_source("import { NotAComponent } from \"tessera-ui/NotAComponent\";\n"
                                 "export function App() { return <NotAComponent />; }\n"),
          "an unregistered component is refused");
    check(app.genui->last_error()->code == "GENUI_COMPONENT_UNREGISTERED",
          "the refusal is named GENUI_COMPONENT_UNREGISTERED, got " +
              app.genui->last_error()->code);
}

void test_on_action_reaches_the_host_with_the_payload() {
    Fixture app;
    std::string action;
    eval::Value payload;
    int calls = 0;
    app.options.on_action = [&](std::string_view name, const eval::Value& value) {
        action.assign(name);
        payload = value;
        ++calls;
    };
    app.build();
    check(app.genui->set_source(kCard), "the card source builds");
    app.settle_frame();
    ui::Node* button = find_role(app.root(), "button");
    check(button != nullptr, "the tessera-ui Button is a scene button");
    if (button == nullptr) {
        return;
    }
    const std::uint64_t id = button->automation_id();
    check(id != 0, "the button has an automation id");
    check(app.tap(id), "the app's real input router taps the button");
    app.settle_frame();
    check(calls == 1, "the host saw exactly one action");
    check(action == "send", "the action name is the model's, got `" + action + "`");
    check(payload.as_int() != nullptr && *payload.as_int() == 7,
          "the payload is the evaluated argument");
}

// A handler that fails keeps the tree, so its nodes keep their click binding. Each further click
// must still reach the handler exactly once (the binding is replaced, not added beside).
void test_a_failing_handler_keeps_one_click_binding() {
    constexpr std::string_view kFailing = R"tsx(export function App() {
  const [s, setS] = useState("0123456789012345678901234567890123456789");
  return (
    <View role="button" onClick={() => { onAction("tap", 1); setS(s + s); }}>
      <Text>Grow</Text>
    </View>
  );
}
)tsx";
    Fixture app;
    app.options.limits.max_value_bytes = 64; // the state fits, its doubled value does not
    int calls = 0;
    app.options.on_action = [&](std::string_view, const eval::Value&) { ++calls; };
    app.build();
    const bool accepted = app.genui->set_source(kFailing);
    check(accepted, "the source with the failing handler builds");
    if (!accepted) {
        tessera::testing::err() << "  " << app.genui->last_error()->code << ": "
                                << app.genui->last_error()->detail << "\n";
        return;
    }
    app.settle_frame();
    ui::Node* button = find_role(app.root(), "button");
    check(button != nullptr, "the source's button is in the scene");
    if (button == nullptr) {
        return;
    }
    const std::uint64_t id = button->automation_id();
    for (int tap = 1; tap <= 4; ++tap) {
        check(app.tap(id), "the button is tapped");
        app.settle_frame();
        check(find_role(app.root(), "button") == button, "the failed handler kept the old tree");
        check(calls == tap, "tap " + std::to_string(tap) + " runs the handler once, total calls " +
                                std::to_string(calls));
    }
    check(app.genui->last_error().has_value() && app.genui->last_error()->code == "GENUI_HANDLER",
          "the handler failure is reported");
    const int before = calls;
    check(app.genui->press(id), "a programmatic press finds the handler");
    check(app.tap(id), "the button is tapped after the press");
    app.settle_frame();
    check(calls == before + 2, "the press and the tap run the handler once each");
}

void test_named_limits_trip_and_keep_the_previous_tree() {
    {
        Fixture app;
        app.options.limits.max_source_bytes = kCard.size();
        app.build();
        check(app.genui->set_source(kCard), "the first source builds");
        app.settle_frame();
        const std::string before = texts(app.root());
        std::string huge(kCard.size() + 1, 'a');
        check(!app.genui->set_source(huge), "an oversized source is refused");
        check(app.genui->last_error()->code == "GENUI_LIMIT_SOURCE_BYTES",
              "the source-byte limit is named, got " + app.genui->last_error()->code);
        app.settle_frame();
        check(texts(app.root()) == before, "the previous tree survives the byte limit");
    }
    {
        Fixture app;
        app.options.limits.max_scene_nodes = 2;
        app.build();
        check(!app.genui->set_source(
                  "export function App() { return <View><Text>a</Text><Text>b</Text>"
                  "<Text>c</Text><Text>d</Text></View>; }"),
              "a tree over the node budget is refused");
        check(app.genui->last_error()->code == "GENUI_LIMIT_NODES",
              "the node limit is named, got " + app.genui->last_error()->code);
    }
    {
        Fixture app;
        app.options.limits.max_scene_depth = 3;
        app.build();
        check(!app.genui->set_source("export function App() { return <View><View><View><View><View>"
                                     "<Text>deep</Text></View></View></View></View></View>; }"),
              "a tree deeper than the depth budget is refused");
        check(app.genui->last_error()->code == "GENUI_LIMIT_DEPTH",
              "the depth limit is named, got " + app.genui->last_error()->code);
    }
    {
        Fixture app;
        app.options.limits.max_build_steps = 50;
        app.build();
        check(app.genui->set_source(kOther), "a small source fits a small build budget");
        app.settle_frame();
        check(!app.genui->set_source(kCard), "a build over the total step budget is refused");
        check(app.genui->last_error()->code == "GENUI_LIMIT_BUILD_STEPS",
              "the build limit is named, got " + app.genui->last_error()->code);
        app.settle_frame();
        check(texts(app.root()) == "Second source", "the previous tree survives the build limit");
    }
    {
        Fixture app;
        std::uint64_t now = 0;
        app.options.clock = [&now] { return now += 1000; };
        app.options.limits.max_stage_ns = 1;
        app.build();
        check(!app.genui->set_source(kOther), "a source that exceeds the stage deadline fails");
        check(app.genui->last_error()->code == "GENUI_LIMIT_TIME",
              "the time limit is named, got " + app.genui->last_error()->code);
    }
    {
        Fixture app;
        std::uint64_t now = 100;
        app.options.clock = [&now] { return now; };
        app.options.max_updates_per_second = 1;
        app.build();
        check(app.genui->set_source(kCard), "the first update is accepted");
        check(!app.genui->set_source(kOther), "the second update in the second is refused");
        check(app.genui->last_error()->code == "GENUI_LIMIT_UPDATE_RATE",
              "the update-rate limit is named, got " + app.genui->last_error()->code);
    }
}

void test_a_static_genui_idles_at_zero_presents() {
    Fixture app;
    app.build();
    check(app.genui->set_source(kCard), "the card source builds");
    app.settle_frame();
    const std::size_t before = app.frames_painted();
    app.advance(10.0);
    check(app.frames_painted() == before, "ten seconds pass with zero presents");
}

} // namespace

int main() {
    test_source_renders_a_tessera_ui_subtree();
    test_a_label_is_required();
    test_a_bad_source_keeps_the_previous_tree();
    test_the_allow_list_denies_a_component();
    test_an_unregistered_component_is_refused();
    test_on_action_reaches_the_host_with_the_payload();
    test_a_failing_handler_keeps_one_click_binding();
    test_named_limits_trip_and_keep_the_previous_tree();
    test_a_static_genui_idles_at_zero_presents();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "genui component tests passed\n";
    return 0;
}
