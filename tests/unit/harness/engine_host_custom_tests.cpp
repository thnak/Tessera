// SPDX-License-Identifier: MIT
//
// Custom-element headless protocol over the concrete host (spec section 11.5): a real
// ElementSceneHost + ElementRegistry + AppHost, driven through the ScriptRunner and the wire
// command handler. Covers snapshot paths (always), `custom` dispatch (when test hooks are
// compiled in), typed snapshot fields, target/host error codes, and the hooks-off build.

#include "tessera/app/host.hpp"
#include "tessera/automation/engine_host.hpp"
#include "tessera/element/custom_element.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/harness/harness_handler.hpp"
#include "tessera/harness/script_runner.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace app = tessera::app;
namespace automation = tessera::automation;
namespace element = tessera::element;
namespace harness = tessera::harness;
namespace ui = tessera::ui;
namespace runtime = tessera::runtime;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "engine_host_custom: " << message << "\n";
        ++failures;
    }
    return condition;
}

class ProbeElement final : public element::CustomElement {
public:
    double intensity = 0.0;
    bool throw_command = false;
    bool handled = true;
    std::string last_event = "none";

    std::expected<void, ui::boundary::Error> on_attach(element::CustomElementContext&) override {
        return {};
    }

    std::expected<void, ui::boundary::Error>
    on_update(const element::CustomElementUpdate& update) override {
        if (update.props != nullptr) {
            intensity = update.props->get_float("intensity");
        }
        return {};
    }

    std::expected<void, ui::boundary::Error> on_resize(tessera::rendering::rhi::Extent2D) override {
        return {};
    }

    element::EventResult on_event(const element::ElementEvent&,
                                  element::CustomEventDispatch&) override {
        return element::EventResult::Ignored;
    }

    std::expected<void, ui::boundary::Error>
    on_render(element::CustomElementRenderContext&) override {
        return {};
    }

    void on_detach() override {}

    element::CustomElementSnapshot snapshot() const override {
        element::CustomElementSnapshot value;
        value.last_event = last_event;
        value.fields = {
            {"state.intensity", "float",
             element::snapshot_value_text(element::PropertyValue::floating(intensity))},
            {"flag", "bool", "true"},
            {"count", "int", "-3"},
            {"state.vec", "vec3", "[1, 2.5, 3]"},
        };
        return value;
    }

#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
    bool on_test_command(std::string_view name, const element::TestArgs& args) override {
        if (throw_command) {
            throw std::runtime_error("command boom");
        }
        if (!handled) {
            return false;
        }
        if (name == "set_intensity") {
            if (const auto value = element::test_arg(args, "value");
                value.has_value() && value->as_float().has_value()) {
                intensity = *value->as_float();
            }
            return true;
        }
        if (name == "set_event") {
            if (const auto value = element::test_arg(args, "name");
                value.has_value() && value->as_string().has_value()) {
                last_event = std::string(*value->as_string());
            }
            return true;
        }
        return false;
    }
#endif
};

ProbeElement* g_last_probe = nullptr;

std::unique_ptr<element::CustomElement> make_probe() {
    auto instance = std::make_unique<ProbeElement>();
    g_last_probe = instance.get();
    return instance;
}

element::ElementManifest probe_manifest() {
    element::ElementManifest manifest;
    manifest.id = "Gauge";
    manifest.cpp_class = "app::Gauge";
    manifest.source = "ui/elements/Gauge.cpp";
    manifest.props = {
        {"intensity", element::PropType::Float, element::PropertyValue::floating(0.8), 0.0, 1.0},
    };
    manifest.shaders = {"gauge"};
    manifest.pipeline_shader = "gauge";
    manifest.pipeline_topology = "triangle_list";
    return manifest;
}

class ZeroClock final : public harness::SessionClock {
public:
    [[nodiscard]] std::uint64_t now_us() const override {
        return 0;
    }
};

class MemorySink final : public harness::ArtifactSink {
public:
    [[nodiscard]] std::expected<void, harness::ProtocolError>
    write(std::string_view path, std::string_view bytes) override {
        writes.emplace_back(std::string(path), std::string(bytes));
        return {};
    }

    std::vector<std::pair<std::string, std::string>> writes;
};

struct Fixture {
    explicit Fixture(std::uint64_t ui_id = 42, bool with_host = true)
        : automation(root, host, loop, make_config(with_host ? &elements : nullptr)) {
        root.set_automation_id(ui_id);
        root.set_bounds({0.0f, 0.0f, 100.0f, 60.0f});
        expect(registry.register_element("Gauge", &make_probe), "probe factory registers");
    }

    [[nodiscard]] static automation::EngineAutomationHost::Config
    make_config(element::ElementSceneHost* bridge) {
        automation::EngineAutomationHost::Config config;
        config.elements = bridge;
        return config;
    }

    bool register_probe(float intensity = 0.5f) {
        element::PropertyBag props;
        props.set_float("intensity", intensity);
        return expect(
            elements.register_element(root, registry, manifest, props, element::FrameInfo{})
                .has_value(),
            "probe element registers");
    }

    bool run(std::string_view steps, harness::ScriptReport& report) {
        const auto parsed = harness::parse_script(std::string(R"({"scriptVersion":1,"steps":[)") +
                                                  std::string(steps) + "]}");
        if (!expect(parsed.has_value(), "script parses")) {
            return false;
        }
        harness::HarnessCommandHandler handler(automation, sink);
        harness::ScriptRunner runner(*parsed, handler, sink, session_clock);
        std::size_t pumps = 0;
        while (runner.pump()) {
            if (++pumps > harness::kMaxScriptSteps) {
                break;
            }
        }
        report = runner.report();
        return report.passed;
    }

    ui::Node root{1};
    runtime::ManualClock clock;
    runtime::RuntimeLoop loop{clock};
    ui::style::CompiledStyleSheet sheet = ui::style::compile_stylesheet("");
    app::AppHost host{root, sheet, loop, app::HostConfig{}};
    element::ElementRegistry registry;
    element::ElementManifest manifest = probe_manifest();
    element::ElementSceneHost elements;
    automation::EngineAutomationHost automation;
    MemorySink sink;
    ZeroClock session_clock;
};

void test_snapshot_and_asserts() {
    Fixture fixture;
    if (!fixture.register_probe(0.5f)) {
        return;
    }
    harness::ScriptReport report;
    const bool passed = fixture.run(R"(
        {"action":"assertCustom","uiId":"42","path":"state.intensity","equals":0.5},
        {"action":"assertCustom","uiId":"42","path":"last_event","equals":"none"},
        {"action":"assertCustom","uiId":"42","path":"element_id","equals":"Gauge"},
        {"action":"assertCustom","uiId":"42","path":"lifecycle","equals":"attached"},
        {"action":"assertCustom","uiId":"42","path":"part_id","equals":0},
        {"action":"assertCustom","uiId":"42","path":"flag","equals":true},
        {"action":"assertCustom","uiId":"42","path":"count","equals":-3},
        {"action":"assertCustom","uiId":"42","path":"state.vec.1","equals":2.5}
    )",
                                    report);
    expect(passed && report.steps_executed == 8, "assertCustom script passes every step");
    expect(fixture.automation.stats().custom_snapshots == 8, "eight snapshots counted");

    const auto snapshot = fixture.automation.custom_snapshot(harness::CustomSnapshotCommand{42});
    expect(snapshot.has_value(), "customSnapshot succeeds");
    if (snapshot.has_value()) {
        expect(snapshot->find("element_id")->as_string() == "Gauge", "snapshot element id");
        expect(snapshot->find("lifecycle")->as_string() == "attached", "snapshot lifecycle");
        expect(snapshot->find("part_id")->as_integer() == 0, "snapshot part id");
        expect(snapshot->find("state.intensity")->as_number() == std::optional<double>{0.5},
               "snapshot float field converts to a number");
        expect(snapshot->find("flag")->as_bool() == true, "snapshot bool field");
        expect(snapshot->find("count")->as_integer() == -3, "snapshot int field");
        const auto* vec = snapshot->find("state.vec")->as_array();
        expect(vec != nullptr && vec->size() == 3 &&
                   (*vec)[1].as_number() == std::optional<double>{2.5},
               "snapshot vector field converts to an array");
    }
    expect(fixture.run(R"({"action":"assertCustom","uiId":"42","path":"state.intensity",
                            "equals":0.9})",
                       report) == false &&
               report.steps[0].error.code == harness::ScriptErrorCode::AssertionFailed,
           "mismatched custom assertion fails");
}

#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
void test_custom_commands() {
    Fixture fixture;
    if (!fixture.register_probe(0.5f)) {
        return;
    }
    harness::ScriptReport report;
    const bool passed = fixture.run(R"(
        {"action":"custom","uiId":"42","command":"set_intensity","args":{"value":0.4}},
        {"action":"custom","uiId":"42","command":"set_event","args":{"name":"select"}},
        {"action":"assertCustom","uiId":"42","path":"state.intensity","equals":0.4},
        {"action":"assertCustom","uiId":"42","path":"last_event","equals":"select"}
    )",
                                    report);
    expect(passed && report.steps_executed == 4, "custom script passes every step");
    expect(fixture.automation.stats().custom_commands == 2, "two custom commands counted");
    expect(fixture.automation.stats().custom_snapshots == 2, "two snapshots counted");
    expect(g_last_probe != nullptr && g_last_probe->intensity == 0.4 &&
               g_last_probe->last_event == "select",
           "custom command mutated the element");

    const auto unhandled = fixture.automation.dispatch_custom(
        harness::CustomCommand{42, "nope", harness::JsonValue::object()});
    expect(unhandled.has_value() && !*unhandled, "unhandled command returns false");
    fixture.run(R"({"action":"custom","uiId":"42","command":"nope"})", report);
    expect(!report.passed && report.steps[0].error.code == harness::ScriptErrorCode::HandlerError &&
               report.steps[0].error.protocol_code ==
                   std::optional<harness::ProtocolErrorCode>{
                       harness::ProtocolErrorCode::InvalidArgument},
           "unhandled custom fails the script as invalidArgument");
}

void test_throwing_command_disables() {
    Fixture fixture;
    if (!fixture.register_probe(0.5f)) {
        return;
    }
    g_last_probe->throw_command = true;
    const auto thrown = fixture.automation.dispatch_custom(
        harness::CustomCommand{42, "set_intensity", harness::JsonValue::object()});
    expect(!thrown.has_value() && thrown.error().code == harness::ProtocolErrorCode::Internal,
           "throwing test command is an internal host fault");
    const auto disabled = fixture.automation.dispatch_custom(
        harness::CustomCommand{42, "set_intensity", harness::JsonValue::object()});
    expect(!disabled.has_value() &&
               disabled.error().code == harness::ProtocolErrorCode::InvalidArgument &&
               disabled.error().message.find("disabled") != std::string::npos,
           "disabled element answers invalidArgument");
    const auto snapshot = fixture.automation.custom_snapshot(harness::CustomSnapshotCommand{42});
    expect(snapshot.has_value() && snapshot->find("lifecycle")->as_string() == "disabled",
           "disabled element snapshot still readable");
}
#else
void test_hooks_compiled_out() {
    Fixture fixture;
    if (!fixture.register_probe(0.5f)) {
        return;
    }
    const auto custom = fixture.automation.dispatch_custom(
        harness::CustomCommand{42, "set_intensity", harness::JsonValue::object()});
    expect(!custom.has_value() &&
               custom.error().code == harness::ProtocolErrorCode::InvalidArgument &&
               custom.error().message.find("compiled out") != std::string::npos,
           "hooks-off build refuses custom commands");
    harness::ScriptReport report;
    fixture.run(R"({"action":"custom","uiId":"42","command":"set_intensity"})", report);
    expect(!report.passed && report.steps[0].error.code == harness::ScriptErrorCode::HandlerError &&
               report.steps[0].error.protocol_code ==
                   std::optional<harness::ProtocolErrorCode>{
                       harness::ProtocolErrorCode::InvalidArgument},
           "hooks-off custom step fails as invalidArgument");
}
#endif

void test_target_errors() {
    // Without a host, both custom commands answer "no custom element host".
    {
        Fixture fixture(42, false);
        const auto custom = fixture.automation.dispatch_custom(
            harness::CustomCommand{42, "set_intensity", harness::JsonValue::object()});
        expect(!custom.has_value() &&
                   custom.error().code == harness::ProtocolErrorCode::InvalidArgument,
               "null element host rejects custom");
        const auto snapshot =
            fixture.automation.custom_snapshot(harness::CustomSnapshotCommand{42});
        expect(!snapshot.has_value() &&
                   snapshot.error().code == harness::ProtocolErrorCode::InvalidArgument,
               "null element host rejects customSnapshot");
    }
    {
        Fixture fixture;
        if (!fixture.register_probe(0.5f)) {
            return;
        }
        const auto missing = fixture.automation.dispatch_custom(
            harness::CustomCommand{999, "set_intensity", harness::JsonValue::object()});
        expect(!missing.has_value() &&
                   missing.error().code == harness::ProtocolErrorCode::UiIdNotFound,
               "unknown uiId is UiIdNotFound");
        const auto bad_args = fixture.automation.dispatch_custom(harness::CustomCommand{
            42, "set_intensity",
            harness::JsonValue::object(
                {{"value", harness::JsonValue::array({harness::JsonValue::integer(1)})}})});
        expect(!bad_args.has_value() &&
                   bad_args.error().code == harness::ProtocolErrorCode::InvalidArgument,
               "non-scalar test arg rejected");

        auto plain = std::make_unique<ui::Node>(43);
        plain->set_automation_id(43);
        plain->set_bounds({0.0f, 0.0f, 10.0f, 10.0f});
        fixture.root.add_child(std::move(plain));
        const auto plain_custom = fixture.automation.dispatch_custom(
            harness::CustomCommand{43, "set_intensity", harness::JsonValue::object()});
        expect(!plain_custom.has_value() &&
                   plain_custom.error().code == harness::ProtocolErrorCode::InvalidArgument,
               "non-hosted target is invalidArgument");
        const auto plain_snapshot =
            fixture.automation.custom_snapshot(harness::CustomSnapshotCommand{43});
        expect(!plain_snapshot.has_value() &&
                   plain_snapshot.error().code == harness::ProtocolErrorCode::InvalidArgument,
               "non-hosted snapshot is invalidArgument");
    }
}

} // namespace

int main() {
    test_snapshot_and_asserts();
#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
    test_custom_commands();
    test_throwing_command_disables();
#else
    test_hooks_compiled_out();
#endif
    test_target_errors();
    if (failures != 0) {
        tessera::testing::err() << "engine_host_custom: " << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
