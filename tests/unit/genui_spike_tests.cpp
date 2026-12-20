// SPDX-License-Identifier: MIT
//
// The generative-UI spike's pipeline and caches (ADR-122, issue #1566): TSX text in a string
// becomes a scene tree in process (parse, analyse, lower, identity, evaluate, build, style,
// layout), the shared IR and the per-instance state are cached, and a woken instance reproduces the
// tree it slept with. There is no generated C++ here on purpose: the point of the sandbox is that
// nothing is compiled.

#include "genui_spike_support.hpp"
#include "scene_preview.hpp"

#include <string>
#include <vector>

namespace {

using namespace genui_test;
namespace cli = tessera::compiler::codegen::cli;

constexpr std::string_view kPlain = R"tsx(import { useState } from "tessera";
export function Counter() {
  const [n, setN] = useState<int>(0);
  return (
    <View aria-label="Add one" onClick={() => setN(n + 1)}>
      <Text>{`Count ${n}`}</Text>
    </View>
  );
}
)tsx";

void test_a_card_with_package_components_builds_and_reacts() {
    const std::string source = gs::fixture("card");
    check(!source.empty(), "the card fixture is readable");
    Sandbox box = make(source);
    check(box.ok(), "the card evaluates to a scene: " + box.error.code + " " + box.error.detail);
    if (!box.ok()) {
        return;
    }
    gs::Instance& card = *box.instance;
    check(card.node_count() == 20,
          "the card scene has 20 nodes, got " + std::to_string(card.node_count()));
    check(has_text(card, "Weekly summary") && has_text(card, "Revenue") &&
              has_text(card, "$12,400"),
          "the card shows its title and values");
    check(!has_text(card, "Orders grew 8 percent over last week."), "the details start hidden");
    const gs::ClickResult shown = card.click("Toggle details");
    check(shown.found && shown.ran.size() >= 1 && !shown.error,
          "the Button press runs the caller's handler");
    check(has_text(card, "Orders grew 8 percent over last week."), "the click shows the details");
    check(card.rebuilds() == 2, "one rebuild per state change");
    (void)card.click("Toggle details");
    check(!has_text(card, "Orders grew 8 percent over last week."),
          "a second click hides them again");
    check(!card.click("No such control").found, "a click on a missing label finds nothing");
}

void test_a_form_with_payload_callbacks_keeps_state_across_a_rebuild() {
    Sandbox box = make(gs::fixture("form"));
    check(box.ok(), "the form evaluates: " + box.error.code + " " + box.error.detail);
    if (!box.ok()) {
        return;
    }
    gs::Instance& form = *box.instance;
    const auto* terms = cell(form, "state::terms");
    check(terms != nullptr && terms->as_bool() != nullptr && !*terms->as_bool(),
          "the terms start unchecked");
    (void)form.click("Save preferences");
    check(!has_text(form, "Saved"), "the disabled Save does nothing");
    // The Checkbox reports its toggle through a scalar payload callback (onChange: (v: bool)).
    const gs::ClickResult toggled = form.click("I accept the terms");
    check(toggled.found && toggled.unrun.empty(), "the scalar payload handler runs");
    terms = cell(form, "state::terms");
    check(terms != nullptr && terms->as_bool() != nullptr && *terms->as_bool(),
          "the payload reached the caller's state");
    (void)form.click("Save preferences");
    check(has_text(form, "Saved"), "an enabled Save confirms");
    (void)form.click("More seats");
    (void)form.click("Team");
    check(has_text(form, "Team"), "a chip selection changes the summary");
    const auto* seats = cell(form, "state::seats");
    check(seats != nullptr && seats->as_int() != nullptr && *seats->as_int() == 2,
          "the seat counter is 2");
}

void test_a_dashboard_switches_tabs() {
    Sandbox box = make(gs::fixture("dashboard"));
    check(box.ok(), "the dashboard evaluates: " + box.error.code + " " + box.error.detail);
    if (!box.ok()) {
        return;
    }
    gs::Instance& dash = *box.instance;
    const std::size_t overview = dash.node_count();
    check(has_text(dash, "Targets") && !has_text(dash, "Recent orders"),
          "the overview tab is showing");
    (void)dash.click("Orders");
    check(has_text(dash, "Recent orders") && !has_text(dash, "Targets"),
          "the orders tab replaces it");
    (void)dash.click("Team");
    check(has_text(dash, "Ada") && has_text(dash, "Grace"), "the team tab maps a state list");
    (void)dash.click("Show details");
    check(has_text(dash, "Ada: merged changes"), "a nested conditional shows the details");
    check(dash.node_count() > 0 && overview > 0, "every tab built a scene");
}

// The in-process pipeline is the scene_preview one: for a source with no package import the two
// documents are byte-identical, so the sandbox is not a second model of the preview.
void test_the_sandbox_scene_is_the_scene_preview_scene() {
    Sandbox box = make(kPlain);
    check(box.ok(), "the counter evaluates: " + box.error.code + " " + box.error.detail);
    if (!box.ok()) {
        return;
    }
    cli::ScenePreviewOptions options;
    options.file = "ui/Genui.tsx";
    options.salt = "genui";
    const std::string reference = cli::scene_preview_document(kPlain, options);
    check(reference == box.instance->snapshot_json(),
          "the sandbox snapshot equals the scene_preview document");
    (void)box.instance->click("Add one");
    check(has_text(*box.instance, "Count 1"), "the handler updated the tree");
}

// How the preview resolves the package: its bundled registry (the build-generated compiled
// components, ADR-140 section 4) answers a bare `tessera-ui/Card`, and the same files staged as
// project files and imported by a relative path resolve through the ordinary file path. Before the
// registry carried more than Field/Form the bare import produced an empty document, which this test
// used to pin.
void test_the_preview_resolves_the_bundled_package() {
    const gs::PackageSources& package = gs::repository_package();
    std::vector<std::string> paths = package.paths();
    std::vector<cli::ProjectFile> files;
    files.push_back({"ui/Genui.tsx", ""}); // the entry, filled in below
    for (const std::string& path : paths) {
        files.push_back({path, *package.find(path)});
    }
    const std::string bare = "import { Card } from \"tessera-ui/Card\";\nexport function A() { "
                             "return <Card title=\"t\"><Text>x</Text></Card>; }\n";
    const std::string relative =
        "import { Card } from \"../packages/tessera-ui/Card\";\nexport function A() { return <Card "
        "title=\"t\"><Text>x</Text></Card>; }\n";
    const auto nodes_of = [&](const std::string& entry) {
        files[0].text = entry;
        const cli::ProjectInput project{files, {}, "ui/Genui.tsx"};
        const std::string document =
            cli::scene_preview_document(project, cli::ScenePreviewOptions{});
        std::size_t count = 0;
        for (std::size_t at = document.find("\"uiId\""); at != std::string::npos;
             at = document.find("\"uiId\"", at + 1)) {
            ++count;
        }
        return count;
    };
    check(nodes_of(bare) > 0,
          "a bare tessera-ui import resolves through the build-generated compiled registry");
    check(nodes_of(relative) > 0,
          "the same component through a relative project import yields a scene");
    check(make(bare).ok(), "the sandbox resolves the bare import through its PackageRoot");
}

void test_compile_is_deterministic() {
    const std::string source = gs::fixture("form");
    Sandbox a = make(source);
    Sandbox b = make(source);
    check(a.ok() && b.ok() && a.instance->snapshot_json() == b.instance->snapshot_json(),
          "two compiles of one source build one tree");
}

void test_a_failed_rebuild_keeps_the_previous_tree() {
    gs::Instance::Options options;
    options.limits.max_scene_nodes = 20; // the card has 20 nodes; opening the details makes 21
    Sandbox box = make(gs::fixture("card"), {}, options);
    check(box.ok(), "the card fits its limit");
    if (!box.ok()) {
        return;
    }
    const std::string before = box.instance->snapshot_json();
    const gs::ClickResult clicked = box.instance->click("Toggle details");
    check(clicked.error && clicked.error->code == "GENUI_LIMIT_NODES",
          "the over-limit rebuild is a diagnostic");
    check(box.instance->snapshot_json() == before, "the previous tree is still the one on screen");
}

void test_the_compile_cache_shares_ir_and_wakes_without_recompiling() {
    gs::CompileCache compiled(64u << 20);
    gs::StateCache states(64u << 20);
    gs::Host host(gs::repository_package(), style(), compiled, states);
    const std::string source = gs::fixture("form");
    const gs::CompileOptions options;
    gs::WakeReport first;
    auto live = host.wake("message-1", source, options, {}, first);
    check(live != nullptr && !first.compile_hit && !first.state_restored,
          "the first wake compiles");
    if (live == nullptr) {
        return;
    }
    (void)live->click("I accept the terms");
    (void)live->click("More seats");
    (void)live->click("More seats");
    const std::string before = live->snapshot_json();
    const gs::State captured = live->capture();
    const gs::CacheKey key = gs::Host::key_for(source, options);
    host.sleep("message-1", key, std::move(live));
    check(states.size() == 1 && states.bytes() > 0, "the state is cached");

    gs::WakeReport second;
    auto woken = host.wake("message-1", source, options, {}, second);
    check(woken != nullptr && second.compile_hit && second.state_restored,
          "the wake hits both caches");
    check(host.compile_count() == 1, "nothing was parsed, analysed or lowered again");
    check(woken != nullptr && woken->snapshot_json() == before,
          "the woken instance reproduces the same tree");
    check(woken != nullptr && woken->capture() == captured, "and holds the same state");
    check(states.size() == 0, "a wake takes the state out of the cache");

    // A second instance of the same source shares the IR but starts from its own initial state.
    gs::WakeReport other;
    auto sibling = host.wake("message-2", source, options, {}, other);
    check(sibling != nullptr && other.compile_hit && !other.state_restored,
          "a sibling shares the IR, not the state");
    check(sibling != nullptr && woken != nullptr && sibling->unit().get() == woken->unit().get(),
          "both instances point at one immutable IR");
    check(sibling != nullptr && sibling->snapshot_json() != before,
          "the sibling shows its own initial state");
}

void test_a_changed_source_never_receives_old_state() {
    gs::CompileCache compiled(64u << 20);
    gs::StateCache states(64u << 20);
    gs::Host host(gs::repository_package(), style(), compiled, states);
    const gs::CompileOptions options;
    gs::WakeReport report;
    auto live = host.wake("m", kPlain, options, {}, report);
    check(live != nullptr, "the counter wakes");
    if (live == nullptr) {
        return;
    }
    (void)live->click("Add one");
    host.sleep("m", gs::Host::key_for(kPlain, options), std::move(live));
    const std::string edited = std::string(kPlain) + "\n";
    gs::WakeReport again;
    auto fresh = host.wake("m", edited, options, {}, again);
    check(fresh != nullptr && !again.compile_hit && !again.state_restored,
          "an edited source recompiles with a cold state");
    check(fresh != nullptr && has_text(*fresh, "Count 0"), "and starts from its initial state");
    check(states.size() == 0, "the stale state was dropped, not kept");
}

void test_the_caches_are_bounded() {
    gs::CompileCache compiled(1);
    gs::StateCache states(1);
    gs::Host host(gs::repository_package(), style(), compiled, states);
    const gs::CompileOptions options;
    gs::WakeReport report;
    for (int index = 0; index < 4; ++index) {
        const std::string source =
            std::string(kPlain) + std::string(static_cast<std::size_t>(index), '\n');
        auto live = host.wake("m" + std::to_string(index), source, options, {}, report);
        check(live != nullptr, "an instance wakes under a tiny budget");
        if (live != nullptr) {
            host.sleep("m" + std::to_string(index), gs::Host::key_for(source, options),
                       std::move(live));
        }
    }
    check(compiled.size() == 1 && compiled.evictions() == 3,
          "the compile cache keeps the newest entry only");
    check(states.size() == 1 && states.evictions() == 3,
          "the state cache evicts least recently used first");
}

void test_the_key_depends_on_the_versions() {
    const gs::Versions base;
    gs::Versions other = base;
    other.package = "tessera-ui@0.2.0";
    check(!(gs::make_key("x", base) == gs::make_key("x", other)),
          "a package version changes the key");
    check(gs::make_key("x", base) == gs::make_key("x", base),
          "the key is a pure function of its inputs");
    check(!(gs::make_key("x", base) == gs::make_key("y", base)), "a source change changes the key");
}

} // namespace

int main() {
    test_a_card_with_package_components_builds_and_reacts();
    test_a_form_with_payload_callbacks_keeps_state_across_a_rebuild();
    test_a_dashboard_switches_tabs();
    test_the_sandbox_scene_is_the_scene_preview_scene();
    test_the_preview_resolves_the_bundled_package();
    test_compile_is_deterministic();
    test_a_failed_rebuild_keeps_the_previous_tree();
    test_the_compile_cache_shares_ir_and_wakes_without_recompiling();
    test_a_changed_source_never_receives_old_state();
    test_the_caches_are_bounded();
    test_the_key_depends_on_the_versions();
    return finish("genui_spike_tests");
}
