// SPDX-License-Identifier: MIT
//
// Custom-element semantics + test-command queries (issue #1432 slice 4, spec sections 10 and
// 11.5): the host's manifest-seeded `semantics` (hook refine/clear/throw, parked-runs-hook,
// disabled-seeds, detached-refuses), the scene bridge's `semantics_for` (found/not-found,
// throwing hook reads false and disables, detached entry reads false), the trace-span surface,
// and `ElementSceneHost::test_command` routing (parked runs, no-entry code, disabled code).
// Local harness (custom_element_scene_test_support.hpp): no tessera_testing link (#454).
// The a11y tree half is a11y_custom_element_tests.cpp.

#include "custom_element_scene_test_support.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/element/custom_element.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/perf_counters.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace element = tessera::element;
namespace ui = tessera::ui;
using namespace custom_element_scene_test;

// A recording element whose `on_semantics` is armable: refine, throw, or count calls. The base
// default fills empties from the manifest, so the seeded path is exercised by NOT overriding.
class SemanticsElement final : public element::CustomElement {
public:
    bool throw_semantics = false;
    bool refine = false;
    bool command_throws = false;
    bool command_handled = true;
    std::string last_command;
    std::vector<std::string>* log = nullptr;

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
        ++semantics_calls;
        if (throw_semantics) {
            throw std::runtime_error("semantics boom");
        }
        if (refine) {
            builder.role = "slider";
            builder.name = "Live gauge";
            builder.value = "42 percent";
            builder.description = "Refined";
            return;
        }
        element::CustomElement::on_semantics(builder);
    }

#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
    bool on_test_command(std::string_view name, const element::TestArgs&) override {
        last_command = std::string(name);
        if (log != nullptr) {
            log->push_back("cmd:" + last_command);
        }
        if (command_throws) {
            throw std::runtime_error("command boom");
        }
        return command_handled;
    }
#endif

    int semantics_calls = 0;
};

std::vector<SemanticsElement*> g_semantics_created;

std::unique_ptr<element::CustomElement> make_semantics_element() {
    auto created = std::make_unique<SemanticsElement>();
    g_semantics_created.push_back(created.get());
    return created;
}

element::ElementManifest semantics_manifest() {
    element::ElementManifest manifest = gauge_manifest();
    manifest.semantics = {"image", "Gauge", "seed value", "A gauge"};
    manifest.focusable = true;
    return manifest;
}

struct SemanticsFixture {
    element::ElementRegistry registry;
    element::ElementManifest manifest = semantics_manifest();
    element::testing::FakeContext fake{manifest};
    element::ElementSceneHost bridge;

    SemanticsFixture() {
        registry.register_element("Gauge", &make_semantics_element);
        g_semantics_created.clear();
    }

    [[nodiscard]] element::FrameInfo frame() {
        return fake.frame();
    }

    [[nodiscard]] SemanticsElement* last_created() {
        return g_semantics_created.empty() ? nullptr : g_semantics_created.back();
    }
};

bool register_ok(SemanticsFixture& fix, ui::Node& node) {
    set_box(node, 120.0f, 80.0f);
    return fix.bridge
        .register_element(node, fix.registry, fix.manifest, gauge_props(0.5), fix.frame())
        .has_value();
}

// --- Host semantics --------------------------------------------------------------

void test_host_seeded_defaults() {
    note_case("host seeds from the manifest, base fills empties");
    SemanticsFixture fix;
    element::ElementHost host{fix.registry};
    element::SemanticsBuilder builder;
    const auto refused = host.semantics(builder);
    expect(!refused.has_value() && refused.error().code == "TESSERA_ELEMENT_NOT_ATTACHED",
           "detached host refuses semantics");
    expect(builder.role.empty() && builder.name.empty() && builder.value.empty() &&
               builder.description.empty(),
           "detached refusal leaves the builder untouched");

    expect(host.attach(fix.manifest, fix.fake.context()).has_value(), "attach ok");
    SemanticsElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    expect(host.semantics(builder).has_value(), "live semantics ok");
    expect(builder.role == "image" && builder.name == "Gauge" && builder.value == "seed value" &&
               builder.description == "A gauge",
           "seeded from the manifest defaults");
    expect(created != nullptr && created->semantics_calls == 1, "hook ran once");

    expect(host.detach().has_value(), "detach ok");
    builder = {};
    expect(!host.semantics(builder).has_value(), "post-detach semantics refused");
}

void test_host_refine_and_clear() {
    note_case("hook refines and clears seeded fields");
    SemanticsFixture fix;
    element::ElementHost host{fix.registry};
    expect(host.attach(fix.manifest, fix.fake.context()).has_value(), "attach ok");
    SemanticsElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        expect(host.detach().has_value(), "cleanup detach ok");
        return;
    }
    created->refine = true;
    element::SemanticsBuilder builder;
    expect(host.semantics(builder).has_value(), "refined semantics ok");
    expect(builder.role == "slider" && builder.name == "Live gauge" &&
               builder.value == "42 percent" && builder.description == "Refined",
           "hook overrode every seeded field");
    expect(host.detach().has_value(), "detach ok");
}

void test_host_throwing_hook_disables_and_disabled_seeds() {
    note_case("throwing hook disables; disabled answers seeds without the hook");
    SemanticsFixture fix;
    element::ElementHost host{fix.registry};
    expect(host.attach(fix.manifest, fix.fake.context()).has_value(), "attach ok");
    SemanticsElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        expect(host.detach().has_value(), "cleanup detach ok");
        return;
    }
    created->throw_semantics = true;
    element::SemanticsBuilder builder;
    const auto boom = host.semantics(builder);
    expect(!boom.has_value() && boom.error().code == "TESSERA_ELEMENT_EXCEPTION",
           "throwing hook returns the _EXCEPTION code");
    expect(host.is_disabled(), "throwing hook disables the element");
    expect(created->semantics_calls == 1, "hook ran once");

    element::SemanticsBuilder seeds;
    const auto answered = host.semantics(seeds);
    expect(answered.has_value(), "disabled semantics still answers");
    expect(seeds.role == "image" && seeds.name == "Gauge" && seeds.value == "seed value" &&
               seeds.description == "A gauge",
           "disabled answers the manifest seeds");
    expect(created->semantics_calls == 1, "hook not called again while disabled");
    expect(host.detach().has_value(), "detach still runs after disable");
}

void test_host_parked_runs_hook() {
    note_case("parked runs the hook (only update/resize/event are suppressed)");
    SemanticsFixture fix;
    element::ElementHost host{fix.registry};
    expect(host.attach(fix.manifest, fix.fake.context()).has_value(), "attach ok");
    SemanticsElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        expect(host.detach().has_value(), "cleanup detach ok");
        return;
    }
    created->refine = true;
    expect(host.park().has_value(), "park ok");
    element::SemanticsBuilder builder;
    expect(host.semantics(builder).has_value(), "parked semantics ok");
    expect(builder.role == "slider" && builder.value == "42 percent", "parked hook ran");
    expect(host.detach().has_value(), "detach while parked ok");
}

// --- Bridge semantics_for ----------------------------------------------------------

void test_bridge_found_plain_and_detached() {
    note_case("bridge semantics_for: found, plain miss, detached miss");
    SemanticsFixture fix;
    ui::Node node(41);
    expect(register_ok(fix, node), "register ok");
    SemanticsElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        expect(fix.bridge.detach(node).has_value(), "cleanup detach ok");
        return;
    }
    created->refine = true;
    element::SemanticsBuilder builder{"sentinel-role", "sentinel", "sentinel", "sentinel"};
    expect(fix.bridge.semantics_for(node, builder), "hosted node found");
    expect(builder.role == "slider" && builder.value == "42 percent", "bridge answer refined");

    ui::Node plain(42);
    element::SemanticsBuilder plain_builder{"keep", "keep", "keep", "keep"};
    expect(!fix.bridge.semantics_for(plain, plain_builder), "plain node not found");
    expect(plain_builder.role == "keep", "plain miss leaves the builder untouched");

    expect(fix.bridge.detach(node).has_value(), "detach ok");
    element::SemanticsBuilder gone{"keep", "keep", "keep", "keep"};
    expect(!fix.bridge.semantics_for(node, gone), "detached entry not found");
    expect(gone.role == "keep", "detached miss leaves the builder untouched");
}

void test_bridge_throwing_hook_reads_false_and_disables() {
    note_case("throwing hook: bridge false, builder untouched, element disabled, next seeds");
    SemanticsFixture fix;
    ui::Node node(43);
    expect(register_ok(fix, node), "register ok");
    SemanticsElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        expect(fix.bridge.detach(node).has_value(), "cleanup detach ok");
        return;
    }
    created->throw_semantics = true;
    element::SemanticsBuilder builder{"keep", "keep", "keep", "keep"};
    expect(!fix.bridge.semantics_for(node, builder), "throwing hook reads not-found");
    expect(builder.role == "keep" && builder.name == "keep", "throw leaves builder untouched");
    element::ElementHost* host = fix.bridge.element_host(node);
    expect(host != nullptr && host->is_disabled(), "throw disabled the hosted element");

    element::SemanticsBuilder seeds;
    expect(fix.bridge.semantics_for(node, seeds), "disabled element answers seeds");
    expect(seeds.role == "image" && seeds.value == "seed value", "seeds are the manifest");
    expect(created->semantics_calls == 1, "hook ran only for the throwing call");
    expect(fix.bridge.detach(node).has_value(), "detach of disabled ok");
}

void test_bridge_parked_and_disabled_still_answer() {
    note_case("parked answers refined, disabled answers seeds through the bridge");
    SemanticsFixture fix;
    ui::Node node(44);
    expect(register_ok(fix, node), "register ok");
    SemanticsElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        expect(fix.bridge.detach(node).has_value(), "cleanup detach ok");
        return;
    }
    created->refine = true;
    expect(fix.bridge.park(node).has_value(), "park ok");
    element::SemanticsBuilder parked;
    expect(fix.bridge.semantics_for(node, parked), "parked node found");
    expect(parked.role == "slider", "parked hook ran");
    expect(fix.bridge.unpark(node).has_value(), "unpark ok");

#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
    created->command_throws = true;
    const auto boom = fix.bridge.test_command(node, "explode", {});
    expect(!boom.has_value(), "throwing command refused");
#else
    created->throw_semantics = true; // no command hook to disable it through
    element::SemanticsBuilder ignored;
    expect(!fix.bridge.semantics_for(node, ignored), "throwing hook reads not-found");
#endif
    element::SemanticsBuilder seeds;
    expect(fix.bridge.semantics_for(node, seeds), "disabled node still found");
    expect(seeds.role == "image" && seeds.name == "Gauge", "disabled answers the seeds");
}

// --- test_command routing ----------------------------------------------------------

void test_bridge_test_command_routing() {
    note_case("test_command: routes, parked runs, no-entry and disabled codes");
    SemanticsFixture fix;
    ui::Node node(45);
    expect(register_ok(fix, node), "register ok");
    SemanticsElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        expect(fix.bridge.detach(node).has_value(), "cleanup detach ok");
        return;
    }
#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
    std::vector<std::string> log;
    created->log = &log;

    const auto handled = fix.bridge.test_command(node, "ping", {});
    expect(handled.has_value() && *handled, "known command handled");
    expect(created->last_command == "ping", "command name reached the element");

    created->command_handled = false;
    const auto refused = fix.bridge.test_command(node, "bogus", {});
    expect(refused.has_value() && !*refused, "unhandled command reads false");

    expect(fix.bridge.park(node).has_value(), "park ok");
    created->command_handled = true;
    const auto parked = fix.bridge.test_command(node, "while-parked", {});
    expect(parked.has_value() && *parked, "parked test command still runs");
    expect(fix.bridge.unpark(node).has_value(), "unpark ok");
#else
    (void)created; // the hooks are compiled out: every routed command answers the named code
    const auto compiled_out = fix.bridge.test_command(node, "ping", {});
    expect(!compiled_out.has_value() &&
               compiled_out.error().code == "TESSERA_ELEMENT_TEST_HOOKS_DISABLED",
           "commands are refused when the hooks are compiled out");
#endif

    ui::Node plain(46);
    const auto no_entry = fix.bridge.test_command(plain, "ping", {});
    expect(!no_entry.has_value() && no_entry.error().code == "TESSERA_ELEMENT_SCENE_NO_ELEMENT",
           "plain node is the scene no-element code");

#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
    created->command_throws = true;
    expect(!fix.bridge.test_command(node, "explode", {}).has_value(), "throwing command refused");
    const auto disabled = fix.bridge.test_command(node, "ping", {});
    expect(!disabled.has_value() && disabled.error().code == "TESSERA_ELEMENT_DISABLED",
           "disabled element refuses commands with the host code");
#endif
}

// --- Trace spans -------------------------------------------------------------------

void test_trace_spans_and_counters() {
    note_case("element.* spans on the borrowed recorder + perf counters");
    SemanticsFixture fix;
    ui::Node node(47);
    expect(register_ok(fix, node), "register ok");

    tessera::diagnostics::TraceRecorder recorder;
    element::ElementHost* host = fix.bridge.element_host(node);
    expect(host != nullptr, "host found");
    if (host == nullptr) {
        expect(fix.bridge.detach(node).has_value(), "cleanup detach ok");
        return;
    }
    host->set_trace_recorder(&recorder);
    const tessera::ui::perf::CounterSnapshot before = tessera::ui::perf::snapshot();
    // Drive one of each: update via the bridge, event directly, detach last (the span must
    // survive its own element).
    const auto traced_update = fix.bridge.update(node, gauge_props(0.5), fix.frame());
    expect(traced_update.has_value(), "traced update ok");
    const auto event_result = host->dispatch_event(element::ElementEvent{});
    expect(event_result.has_value(), "event span call ok");
    const auto detached = host->detach();
    expect(detached.has_value(), "detach ok");
    const tessera::ui::perf::CounterSnapshot after = tessera::ui::perf::snapshot();
    const tessera::ui::perf::CounterSnapshot moved = tessera::ui::perf::delta(before, after);
    const auto counter = [&moved](tessera::ui::perf::Counter which) {
        return moved[static_cast<std::size_t>(which)];
    };
    expect(counter(tessera::ui::perf::Counter::ElementUpdate) == 1, "update counter bumped");
    expect(counter(tessera::ui::perf::Counter::ElementEvent) == 1, "event counter bumped");
    expect(counter(tessera::ui::perf::Counter::ElementDetach) == 1, "detach counter bumped");
    expect(counter(tessera::ui::perf::Counter::ElementAttach) == 0,
           "attach span predates the recorder attach");
    expect(counter(tessera::ui::perf::Counter::ElementRender) == 0,
           "render reserved until the render slice");

#if defined(TESSERA_ENABLE_TRACING)
    std::vector<std::string> names;
    for (const tessera::diagnostics::TraceEvent& event : recorder.events()) {
        names.emplace_back(event.name);
        expect(event.category == tessera::diagnostics::TraceCategory::Frame,
               "element spans live in the frame category");
    }
    expect(names.size() == 6, "three begin/end pairs recorded");
    if (names.size() == 6) {
        expect(names[0] == "element.update" && names[1] == "element.update", "update span pair");
        expect(names[2] == "element.event" && names[3] == "element.event", "event span pair");
        expect(names[4] == "element.detach" && names[5] == "element.detach", "detach span pair");
    }
#endif
    host->set_trace_recorder(nullptr);
    expect(fix.bridge.detach(node).has_value(), "cleanup detach ok");
}

} // namespace

int main() {
    test_host_seeded_defaults();
    test_host_refine_and_clear();
    test_host_throwing_hook_disables_and_disabled_seeds();
    test_host_parked_runs_hook();
    test_bridge_found_plain_and_detached();
    test_bridge_throwing_hook_reads_false_and_disables();
    test_bridge_parked_and_disabled_still_answer();
    test_bridge_test_command_routing();
    test_trace_spans_and_counters();
    return g_failures == 0 ? 0 : 1;
}
