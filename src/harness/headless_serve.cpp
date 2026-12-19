// SPDX-License-Identifier: MIT

#include "tessera/app/host.hpp"
#include "tessera/automation/engine_host.hpp"
#include "tessera/automation/fixture_scene.hpp"
#include "tessera/automation/manifest_scene.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/harness/artifact_sink.hpp"
#include "tessera/harness/harness_handler.hpp"
#include "tessera/harness/headless_serve.hpp"
#include "tessera/harness/script.hpp"
#include "tessera/harness/serve.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <optional>
#include <string>
#include <utility>

namespace tessera::harness {
namespace {

constexpr double kTickSeconds = 1.0 / 60.0;

} // namespace

int run_headless_serve(LineTransport& transport, std::string_view output_directory,
                       bool diagnostics_enabled, const std::atomic<bool>* stop, TextSink& err,
                       const automation::AppManifest* app, std::string_view trace_path) {
    SinkWriter err_writer(err);
    const ScriptProfile profile;
    ui::Node root(1);
    std::optional<automation::FixtureScene> fixture;
    std::optional<automation::ManifestScene> manifest_scene;
    if (app != nullptr) {
        manifest_scene.emplace(root, *app);
    } else {
        fixture.emplace(root);
    }
    const std::string stylesheet = app != nullptr
                                       ? automation::ManifestScene::stylesheet(*app)
                                       : std::string(automation::FixtureScene::stylesheet());

    runtime::ManualClock clock;
    runtime::RuntimeLoop loop(clock);
    const bool trace_requested = !trace_path.empty();
    diagnostics::TraceRecorder trace(4096);
    if (trace_requested) {
        trace.set_clock(&clock);
        trace.start();
    }
    app::HostConfig config;
    config.width = static_cast<float>(profile.width);
    config.height = static_cast<float>(profile.height);
    config.dpi_scale = static_cast<float>(profile.scale);
    if (trace_requested) {
        config.trace = &trace;
    }
    app::AppHost host(root, ui::style::compile_stylesheet(stylesheet), loop, config);
    (void)host.begin_frame(0.0);
    host.end_frame();

    diagnostics::MetricsRegistry metrics;
    automation::EngineAutomationHost::Config host_config;
    if (app != nullptr) {
        host_config.annotations = automation::annotations_from_manifest(*app);
    }
    if (manifest_scene.has_value()) {
        host_config.virtual_collections = &manifest_scene->virtual_collections();
    }
    automation::EngineAutomationHost automation_host(root, host, loop, std::move(host_config));
    automation::AutomationDiagnostics hooks;
    hooks.trace = &trace;
    hooks.metrics = &metrics;
    hooks.enabled = diagnostics_enabled;
    automation_host.set_diagnostics(hooks);

    FileArtifactSink sink;
    HarnessHandlerConfig handler_config;
    handler_config.output_directory = std::string(output_directory);
    HarnessCommandHandler handler(automation_host, sink, handler_config);

    SteadySessionClock session_clock;
    ServeOptions options;
    options.stop = stop;
    options.on_tick = [&clock, &loop] {
        clock.advance(kTickSeconds);
        (void)loop.tick();
    };
    (void)serve(transport, handler, session_clock, options);
    if (trace_requested) {
        trace.stop();
        const std::string document = diagnostics::to_perfetto_trace_json(trace);
        if (auto written = sink.write(trace_path, document); !written.has_value()) {
            err_writer << "tessera headless: cannot write '" << trace_path
                       << "': " << written.error().message << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace tessera::harness
