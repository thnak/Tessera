// SPDX-License-Identifier: MIT
//
// Tier 1 accessibility test (issue #1816, docs/specs/accessibility-v1.md section 9): the real
// AT-SPI provider of `click_demo --windowed`, read over a real accessibility bus on Xvfb. It runs
// under `dbus-run-session`; what the application must expose is in
// tests/a11y/scenarios/click_demo.scenario.
//
//   atspi_click_demo_tests <click_demo> <scenario>                  the whole scenario
//   atspi_click_demo_tests <click_demo> <scenario> --unnamed-button the negative fixture
//   atspi_click_demo_tests <click_demo> <scenario> --no-bus         accessibility unavailable
//
// Exit code 77 (skipped) without a DISPLAY.

#include "atspi_app.hpp"
#include "atspi_client.hpp"
#include "atspi_scenario.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace atspi_test;

constexpr std::string_view kEventMemberState = "StateChanged";
constexpr std::string_view kDiagnostic = "TESSERA_A11Y_UNSUPPORTED:";
const Ref kDesktop{"org.a11y.atspi.Registry", "/org/a11y/atspi/accessible/root"};

bool failed(const std::string& what) {
    std::fprintf(stderr, "atspi_click_demo: %s\n", what.c_str());
    return false;
}

struct Node {
    Ref ref;
    std::string name;
    std::string line; // the node in the scenario's notation
};

// Pre-order walk of the application's tree, one scenario line per node.
bool walk(Client& client, const Ref& ref, int depth, std::vector<Node>& out) {
    const auto name = client.string_property(ref, "org.a11y.atspi.Accessible", "Name");
    const auto role = client.role(ref);
    const auto states = client.states(ref);
    const auto bounds = client.extents(ref);
    const auto interfaces = client.interfaces(ref);
    const auto children = client.children(ref);
    if (!name || !role || !states || !bounds || !interfaces || !children) {
        return failed(client.error());
    }
    std::vector<std::string> actions;
    if (std::find(interfaces->begin(), interfaces->end(), "org.a11y.atspi.Action") !=
        interfaces->end()) {
        auto names = client.action_names(ref);
        if (!names) {
            return failed(client.error());
        }
        actions = std::move(*names);
    }
    out.push_back({ref, *name, describe_node(depth, *role, *name, *states, actions, *bounds)});
    for (const Ref& child : *children) {
        const auto parent = client.parent(child);
        if (!parent || !(*parent == ref)) {
            return failed("a child does not name its parent: " + child.path);
        }
        if (depth >= kMaxTreeDepth || !walk(client, child, depth + 1, out)) {
            return false;
        }
    }
    return true;
}

bool matches(const std::vector<Node>& tree, const std::vector<std::string>& expected,
             const char* when) {
    bool same = tree.size() == expected.size();
    for (std::size_t index = 0; same && index < tree.size(); ++index) {
        same = tree[index].line == expected[index];
    }
    if (same) {
        return true;
    }
    std::string report = std::string("tree mismatch ") + when + "\n  expected:";
    for (const std::string& line : expected) {
        report += "\n    " + line;
    }
    report += "\n  got:";
    for (const Node& node : tree) {
        report += "\n    " + node.line;
    }
    return failed(report);
}

// The node a scenario selector (`role "name"`) picks: the first line that starts with it.
std::optional<Node> selected(const std::vector<Node>& tree, const std::string& selector) {
    for (const Node& node : tree) {
        const std::string_view line = node.line;
        if (line.substr(line.find_first_not_of(' ')).starts_with(selector)) {
            return node;
        }
    }
    return std::nullopt;
}

// The application that registers with the desktop next; its tree root.
std::optional<Ref> wait_application(Client& client) {
    const auto added = client.wait_event(
        [](const Event& event) {
            return event.source.path == kDesktop.path && event.member == "ChildrenChanged" &&
                   event.detail == "add";
        },
        "the application to appear under the registry root");
    if (!added) {
        return std::nullopt;
    }
    const auto listed = client.children(kDesktop);
    if (!listed || std::find(listed->begin(), listed->end(), added->object) == listed->end()) {
        return std::nullopt;
    }
    return added->object;
}

bool exit_clean(App& app) {
    app.close_window();
    const auto status = app.wait_exit();
    if (!status || *status != 0) {
        return failed("the application did not exit cleanly after close:\n" + app.output());
    }
    if (app.output().find("click-demo: atspi-workers=0") == std::string::npos) {
        return failed("an AT-SPI worker outlived the window:\n" + app.output());
    }
    return true;
}

bool run_scenario(Client& client, App& app, const Scenario& scenario) {
    const auto root = wait_application(client);
    if (!root) {
        return failed(client.error() + "\n" + app.output());
    }
    const auto desktop = client.parent(*root);
    if (!desktop || desktop->path != kDesktop.path) {
        return failed("the application root's parent is not the desktop: " +
                      (desktop ? desktop->bus + desktop->path : std::string("?")));
    }
    const auto toolkit = client.string_property(*root, "org.a11y.atspi.Application", "ToolkitName");
    if (!toolkit || *toolkit != "Tessera") {
        return failed("toolkit name: " + client.error());
    }

    std::vector<Node> tree;
    if (!walk(client, *root, 0, tree) || !matches(tree, scenario.initial, "at start")) {
        return false;
    }
    const auto threads = app.thread_names();
    if (std::find(threads.begin(), threads.end(), "tessera-atspi") == threads.end()) {
        return failed("no AT-SPI worker thread to check at close");
    }

    // Action.DoAction changes application state, and the change is announced.
    const auto button = selected(tree, scenario.action);
    if (!button || client.do_action(button->ref, 0) != std::optional<bool>(true)) {
        return failed("DoAction on \"" + scenario.action + "\": " + client.error());
    }
    const auto renamed = client.wait_event(
        [&scenario](const Event& event) {
            return event.member == "PropertyChange" && event.detail == "accessible-name" &&
                   event.text == scenario.action_result;
        },
        "the name change " + scenario.action_result);
    if (!renamed) {
        return failed(client.error() + "\n" + app.output() + "threads " +
                      std::to_string(app.thread_names().size()));
    }
    tree.clear();
    if (!walk(client, *root, 0, tree) || !matches(tree, scenario.after_action, "after DoAction")) {
        return false;
    }

    // Tab moves focus in painted order, and each move is an event.
    for (const std::string& name : scenario.tab_order) {
        const auto target = selected(tree, name);
        if (!target) {
            return failed("no node " + name);
        }
        app.press_tab();
        const auto focused = client.wait_event(
            [](const Event& event) {
                return event.member == kEventMemberState && event.detail == "focused" &&
                       event.detail1 == 1;
            },
            "focus on " + name);
        if (!focused || focused->source.path != target->ref.path) {
            return failed("focus did not move to " + name + " " + client.error());
        }
        const auto states = client.states(target->ref);
        if (!states || !has_state(*states, "focused")) {
            return failed(name + " does not report the focused state");
        }
    }

    // A resize moves the extents, and says so.
    app.resize(scenario.resize_width, scenario.resize_height);
    const auto moved = client.wait_event(
        [&root](const Event& event) {
            return event.member == "BoundsChanged" && event.source.path == root->path;
        },
        "BoundsChanged after the resize");
    if (!moved) {
        return failed(client.error());
    }
    tree.clear();
    if (!walk(client, *root, 0, tree) || !matches(tree, scenario.after_resize, "after resize")) {
        return false;
    }
    return exit_clean(app);
}

// The fixture without the button's name must fail the same comparison, on that node.
bool run_negative(Client& client, App& app, const Scenario& scenario) {
    const auto root = wait_application(client);
    if (!root) {
        return failed(client.error() + "\n" + app.output());
    }
    std::vector<Node> tree;
    if (!walk(client, *root, 0, tree)) {
        return false;
    }
    std::size_t differences = 0;
    bool unnamed_button = false;
    for (std::size_t index = 0; index < tree.size() && index < scenario.initial.size(); ++index) {
        if (tree[index].line != scenario.initial[index]) {
            ++differences;
            unnamed_button = tree[index].name.empty() &&
                             scenario.initial[index].find(scenario.action) != std::string::npos;
        }
    }
    if (tree.size() != scenario.initial.size() || differences != 1 || !unnamed_button) {
        (void)matches(tree, scenario.initial, "(negative fixture: only the name may differ)");
        return failed("the removed accessible name was not detected as the only difference");
    }
    return exit_clean(app);
}

bool run_without_bus(App& app) {
    if (!app.wait_output(kDiagnostic)) {
        return failed("no " + std::string(kDiagnostic) + " line:\n" + app.output());
    }
    // The window still takes input: Tab moves focus, which the sample prints.
    app.press_tab();
    if (!app.wait_output("click-demo: focus Button")) {
        return failed("Tab did not reach the window:\n" + app.output());
    }
    if (!exit_clean(app)) {
        return false;
    }
    const std::string& output = app.output();
    if (output.find(kDiagnostic) != output.rfind(kDiagnostic)) {
        return failed("more than one diagnostic:\n" + output);
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: atspi_click_demo_tests <click_demo> <scenario> [mode]\n");
        return 2;
    }
    if (std::getenv("DISPLAY") == nullptr) {
        std::printf("atspi_click_demo: skipped (no DISPLAY)\n");
        return 77;
    }
    const std::string_view mode = argc > 3 ? std::string_view(argv[3]) : std::string_view{};
    const auto scenario = load_scenario(argv[2]);
    if (!scenario) {
        return failed(std::string("cannot read ") + argv[2]) ? 0 : 2;
    }
    std::vector<std::string> command{argv[1], "--windowed"};
    if (mode == "--unnamed-button") {
        command.emplace_back("--unnamed-button");
    }

    Client client;
    if (mode == "--no-bus") {
        (void)setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/atspi-test", 1);
    } else if (!client.connect()) {
        return failed("cannot reach the accessibility bus: " + client.error()) ? 0 : 1;
    }
    App app;
    if (!app.start(command, scenario->title)) {
        return failed("no window titled " + scenario->title + ":\n" + app.output()) ? 0 : 1;
    }
    bool ok = false;
    if (mode == "--no-bus") {
        ok = run_without_bus(app);
    } else if (mode == "--unnamed-button") {
        ok = run_negative(client, app, *scenario);
    } else {
        ok = run_scenario(client, app, *scenario);
    }
    if (ok) {
        std::printf("atspi_click_demo: ok\n");
    }
    return ok ? 0 : 1;
}
