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
#include "scene_session.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/state_snapshot.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"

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

constexpr const char* kSlow = R"(
import { useState, useAsyncEffect } from "tessera";
export function Slow(): Node {
  const [who, setWho] = useState<string>("nobody");
  const [status, setStatus] = useState<string>("idle");
  useAsyncEffect(async () => {
    setStatus("saving");
    await sleep(100);
    setStatus(`saved ${who}`);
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
    expect(text_cell(session.state(), "state::status") == "saving",
           "the mount run reaches its first await, got " + text_cell(session.state(), "state::status"));
    expect(session.pending_tasks() == 1, "one run is suspended at the sleep");
    session.advance(60);
    expect(text_cell(session.state(), "state::status") == "saving" && session.pending_tasks() == 1,
           "60 ms in, the delay has not elapsed");
    session.advance(40);
    expect(text_cell(session.state(), "state::status") == "saved nobody",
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
    session.click(button);
    expect(text_cell(session.state(), "state::who") == "Ada", "the click changed the dependency");
    expect(session.pending_tasks() == 1, "the second run waits its own 100 ms");
    session.advance(99);
    expect(text_cell(session.state(), "state::status") == "saving",
           "the second run has not woken yet");
    session.advance(1);
    expect(text_cell(session.state(), "state::status") == "saved Ada",
           "the second run finishes, got " + text_cell(session.state(), "state::status"));
    expect(session.pending_tasks() == 0, "no run is left");
}

} // namespace

int main() {
    test_sleep_suspends_until_advance();
    test_dep_change_cancels_the_suspended_run();
    if (failures != 0) {
        tessera::testing::err() << "scene_async_effects: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_async_effects: ok\n";
    return 0;
}
