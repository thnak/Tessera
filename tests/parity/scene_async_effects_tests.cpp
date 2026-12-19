// SPDX-License-Identifier: MIT
//
// Async effects in the preview session (ADR-104, jsx-subset-v1-jsx.md section 12.2): a
// `useAsyncEffect` body runs as a task split at its `await` actions. `await sleep` suspends
// until the session clock advances past the delay; an awaited service call goes through the
// host-installed request function and binds its result; a changed dependency cancels the run
// in flight, so it never reaches its next setter. Deterministic: session time is a counter
// the test advances by hand, and the service is a function.

#include "scene_evaluate.hpp"
#include "scene_preview.hpp"
#include "scene_project.hpp"
#include "scene_session.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/state_snapshot.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace ui = tessera::ui;
namespace eval = tessera::compiler::eval;

int failures = 0;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_async_effects: " << message << "\n";
        ++failures;
    }
    return condition;
}

ui::style::CompiledStyleSheet preview_sheet() {
    return ui::style::compile_stylesheet("View { display: flex; flex-direction: column; }\n"
                                         "Text { display: block; height: 24px; font-size: 16px; }\n"
                                         "Button { width: 120px; height: 32px; }\n");
}

std::string text_cell(const ui::StateSnapshot& state, std::string_view name) {
    for (const ui::StateCell& cell : state) {
        if (cell.name != name) {
            continue;
        }
        if (const std::string* value = std::get_if<std::string>(&cell.value)) {
            return *value;
        }
        return "(not a string)";
    }
    return "(missing)";
}

std::uint64_t first_button_id(const cli::EvaluatedScene& evaluated) {
    struct Walk {
        static std::uint64_t find(const tessera::compiler::ir::Node& node) {
            if (node.kind == tessera::compiler::ir::NodeKind::Button &&
                !node.automation_id.empty()) {
                return std::stoull(node.automation_id);
            }
            for (const auto& child : node.children) {
                if (const std::uint64_t found = find(child); found != 0) {
                    return found;
                }
            }
            return 0;
        }
    };
    return Walk::find(evaluated.selected().root);
}

cli::ScenePreviewOptions preview_options() {
    cli::ScenePreviewOptions made;
    made.file = "ui/Preview.tsx";
    made.salt = "preview";
    return made;
}

std::string analyze_error(std::string_view text) {
    namespace jsx = tessera::compiler::jsx;
    namespace rules = tessera::compiler::rules;
    auto parsed = jsx::parse_module(text);
    if (!parsed.ok()) {
        return "parse";
    }
    jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.severity == jsx::Severity::Error) {
            return std::string(diagnostic.code) + ": " + diagnostic.message;
        }
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    for (const jsx::Diagnostic& diagnostic : analyzed.diagnostics) {
        return std::string(diagnostic.code) + ": " + diagnostic.message;
    }
    return "no analyzed diagnostics (lowering?)";
}

constexpr const char* kSlow = R"(
import { useState, useAsyncEffect } from "tessera";
export function Slow(): Node {
  const [who, setWho] = useState<string>("nobody");
  const [status, setStatus] = useState<string>("idle");
  useAsyncEffect(async () => {
    setStatus(`saving ${who}`);
    await sleep(100);
    setStatus("done");
  }, [who]);
  return (
    <View>
      <Text>{status}</Text>
      <Button onClick={() => setWho("Ada")}>Pick Ada</Button>
    </View>
  );
}
)";

// The mount run waits at its sleep; only an advance past the wake resumes it.
void test_sleep_suspends_until_advance() {
    auto evaluated =
        cli::evaluate_source(kSlow, preview_options().file, preview_options().salt, "Slow");
    if (!expect(evaluated.has_value(), "the slow source evaluates")) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    if (!expect(session.built(), "the slow scene builds")) {
        return;
    }
    expect(text_cell(session.state(), "state::status") == "saving nobody",
           "the mount run reaches its first await, got " +
               text_cell(session.state(), "state::status"));
    expect(session.pending_tasks() == 1, "one run is suspended at the sleep");
    session.advance(60);
    expect(text_cell(session.state(), "state::status") == "saving nobody" &&
               session.pending_tasks() == 1,
           "60 ms in, the delay has not elapsed");
    session.advance(40);
    expect(text_cell(session.state(), "state::status") == "done",
           "at the wake the run finishes, got " + text_cell(session.state(), "state::status"));
    expect(session.pending_tasks() == 0, "the finished run is gone");
    expect(session.effect_failures().empty(), "no failure is recorded");
}

// A changed dependency cancels the run in flight: its setter after the sleep never lands.
void test_dep_change_cancels_the_suspended_run() {
    auto evaluated =
        cli::evaluate_source(kSlow, preview_options().file, preview_options().salt, "Slow");
    if (!expect(evaluated.has_value(), "the slow source evaluates")) {
        return;
    }
    const std::uint64_t button = first_button_id(*evaluated);
    if (!expect(button != 0, "the pick button has an automation id")) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    if (!expect(session.built(), "the slow scene builds")) {
        return;
    }
    const cli::PreviewClickResult click = session.click(button);
    expect(click.found, "the pick button was found");
    expect(text_cell(session.state(), "state::who") == "Ada",
           "the click changed the dependency, got " + text_cell(session.state(), "state::who"));
    expect(session.pending_tasks() == 1, "the second run waits its own 100 ms");
    session.advance(99);
    expect(text_cell(session.state(), "state::status") == "saving Ada",
           "the second run has not woken yet");
    session.advance(1);
    expect(text_cell(session.state(), "state::status") == "done",
           "the second run finishes (the cancelled run never wrote), got " +
               text_cell(session.state(), "state::status"));
    expect(session.pending_tasks() == 0, "no run is left");
}

constexpr const char* kLookup = R"(
import { useState, useAsyncEffect, useService } from "tessera";
export function Lookup(): Node {
  const ledger = useService<Ledger>();
  const [customer, setCustomer] = useState<string>("");
  const [total, setTotal] = useState<int>(0);
  const [status, setStatus] = useState<string>("idle");
  useAsyncEffect(async () => {
    try {
      const t = await ledger.totalFor(customer);
      setTotal(t);
      setStatus("done");
    } catch (e) {
      setStatus(e);
    }
  }, [customer]);
  return (
    <View>
      <Text>{status}</Text>
      <Text>{total}</Text>
      <Button onClick={() => setCustomer("Ada")}>Ask Ada</Button>
      <Button onClick={() => setCustomer("Grace")}>Ask Grace</Button>
      <Button onClick={() => setCustomer("Zed")}>Ask Zed</Button>
    </View>
  );
}
)";

std::string int_cell(const ui::StateSnapshot& state, std::string_view name) {
    for (const ui::StateCell& cell : state) {
        if (cell.name != name) {
            continue;
        }
        if (const int* value = std::get_if<int>(&cell.value)) {
            return std::to_string(*value);
        }
        return "(not an int)";
    }
    return "(missing)";
}

// An awaited service call binds its result; a refusal reaches the catch as its text.
void test_awaited_call_binds_result_and_catch_gets_error() {
    static constexpr const char* kManifest = R"json({
  "version": 1,
  "services": [
    {
      "id": "demo.ledger",
      "name": "Ledger",
      "cpp": { "type": "demo::Ledger", "header": "demo/ledger.hpp" },
      "methods": [
        {
          "name": "totalFor",
          "params": [{ "name": "customer", "type": "string" }],
          "returns": "int",
          "async": true
        }
      ]
    }
  ]
}
)json";
    cli::ProjectInput input;
    const std::array<cli::ProjectFile, 1> sources{{{preview_options().file, kLookup}}};
    input.sources = sources;
    input.entry = preview_options().file;
    input.services_manifest = kManifest;
    auto evaluated = cli::evaluate_project(input, preview_options().salt, "Lookup");
    if (!evaluated) {
        expect(false, "the lookup source evaluates: " + evaluated.error().detail + " | " +
                          analyze_error(kLookup));
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    session_options.service_request =
        [](std::string_view target, std::string_view method,
           const std::vector<eval::Value>& args) -> std::expected<eval::Value, std::string> {
        if (target != "svc::ledger" || method != "totalFor" || args.size() != 1 ||
            args[0].as_string() == nullptr) {
            return std::unexpected("bad call");
        }
        if (*args[0].as_string() == "Ada") {
            return eval::Value::of_int(42);
        }
        if (*args[0].as_string() == "Grace") {
            return eval::Value::of_int(7);
        }
        return std::unexpected(std::string("no such customer"));
    };
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    if (!expect(session.built(), "the lookup scene builds")) {
        return;
    }
    expect(text_cell(session.state(), "state::status") == "no such customer",
           "the mount run's refusal reaches the catch, got " +
               text_cell(session.state(), "state::status"));
    expect(int_cell(session.state(), "state::total") == "0", "the total stays at its initial");
    expect(session.pending_tasks() == 0 && session.effect_failures().empty(),
           "the caught run ends cleanly");
    // The mount run asked for "" and was refused; asking for Ada re-runs the effect.
    const std::uint64_t button = first_button_id(*evaluated);
    expect(button != 0, "a button has an automation id");
    const cli::PreviewClickResult click = session.click(button);
    expect(click.found && text_cell(session.state(), "state::status") == "done",
           "the awaited call's result reaches state, got " +
               text_cell(session.state(), "state::status"));
    expect(int_cell(session.state(), "state::total") == "42", "the bound result was set");
    expect(session.effect_runs() == 2, "mount plus one dependency change started two runs");
}

// Without a request function an awaited call fails its run by name, and no setter lands.
void test_await_without_channel_fails_named() {
    static constexpr const char* kManifest = R"json({
  "version": 1,
  "services": [
    {
      "id": "demo.ledger",
      "name": "Ledger",
      "cpp": { "type": "demo::Ledger", "header": "demo/ledger.hpp" },
      "methods": [
        {
          "name": "totalFor",
          "params": [{ "name": "customer", "type": "string" }],
          "returns": "int",
          "async": true
        }
      ]
    }
  ]
}
)json";
    cli::ProjectInput input;
    const std::array<cli::ProjectFile, 1> sources{{{preview_options().file, kLookup}}};
    input.sources = sources;
    input.entry = preview_options().file;
    input.services_manifest = kManifest;
    auto evaluated = cli::evaluate_project(input, preview_options().salt, "Lookup");
    if (!expect(evaluated.has_value(), "the lookup source evaluates")) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    if (!expect(session.built(), "the lookup scene builds")) {
        return;
    }
    // The effect body is one `try`: with no channel the await fails inside it, the catch
    // binds that text to `state::status`, and nothing is left for the host to report.
    expect(text_cell(session.state(), "state::status") ==
               "no service request function is installed",
           "the catch receives the missing-channel text, got " +
               text_cell(session.state(), "state::status"));
    expect(session.effect_failures().empty(), "a caught failure is not reported to the host");
    expect(int_cell(session.state(), "state::total") == "0", "no setter after the failed await");
}

// Repeated dependency flips spend the run budget and then stop, by name.
void test_effect_run_limit_is_spent() {
    constexpr const char* kFlip = R"(
import { useState, useAsyncEffect } from "tessera";
export function Flip(): Node {
  const [on, setOn] = useState<bool>(false);
  useAsyncEffect(async () => {
    setOn(on);
    await sleep(10);
  }, [on]);
  return (
    <View>
      <Button onClick={() => setOn(!on)}>Flip</Button>
    </View>
  );
}
)";
    auto evaluated =
        cli::evaluate_source(kFlip, preview_options().file, preview_options().salt, "Flip");
    if (!evaluated) {
        expect(false, "the flip source evaluates: " + evaluated.error().detail + " | " +
                          analyze_error(kFlip));
        return;
    }
    const std::uint64_t button = first_button_id(*evaluated);
    if (!expect(button != 0, "the pick button has an automation id")) {
        return;
    }
    const ui::style::CompiledStyleSheet sheet = preview_sheet();
    cli::PreviewSession::Options session_options;
    session_options.max_effect_runs = 3;
    cli::PreviewSession session(evaluated->module, evaluated->selected(), sheet, session_options);
    if (!expect(session.built(), "the slow scene builds")) {
        return;
    }
    for (int flip = 0; flip < 5; ++flip) {
        const cli::PreviewClickResult click = session.click(button);
        expect(click.found, "each flip click finds its button");
    }
    bool spent = false;
    for (const std::string& failure : session.effect_failures()) {
        spent = spent || failure == "the effect run limit is spent";
    }
    expect(spent, "the run limit is spent and named");
    expect(session.effect_runs() > 3, "every flip spent a start");
}

} // namespace

int main() {
    test_sleep_suspends_until_advance();
    test_dep_change_cancels_the_suspended_run();
    test_awaited_call_binds_result_and_catch_gets_error();
    test_await_without_channel_fails_named();
    test_effect_run_limit_is_spent();
    if (failures != 0) {
        tessera::testing::err() << "scene_async_effects: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_async_effects: ok\n";
    return 0;
}
