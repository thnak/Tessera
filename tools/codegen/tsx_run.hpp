// SPDX-License-Identifier: MIT

#pragma once

#include "diagnostic_record.hpp"
#include "scene_preview.hpp"
#include "scene_project.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/ui/scene/state_snapshot.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// tessera_tsx's run types: what one build-and-drive run reports. The
// execution lives in `tsx_steps.cpp` (one PreviewSession, one step at a
// time), the orchestration in `tsx_run.cpp` (evaluate -> session -> steps,
// the preview's own stage order), the serializers in `tsx_report.cpp`, and
// the stage timings in `tsx_profile.cpp`. This header names the results and
// the caller's knobs; it carries no engine state of its own.
//
// The run is deterministic apart from the profile's wall times (labelled
// as such): no timestamps, no random ids. A step's `ran`/`unrun` are the
// handler ids the session's dispatch reached, in the order it reached
// them, with the first unrun handler's reason beside them.
namespace tessera::compiler::codegen::cli {

// One script step, after parsing. The kinds extend the parity grammar
// (`click <automationId>`, `call <id> [arg...]`) with the input steps the
// preview session already dispatches: `click-label` resolves a visible
// label first, `type`/`key` drive the focused field, and `advance`/
// `settle`/`snapshot`/`state` are reported no-ops (the preview owns no
// clock to advance, and every dispatch already settles its tree).
struct TsxStep {
    std::string kind; // click, click-label, call, type, key, advance, settle, snapshot, state
    std::uint64_t automation_id = 0; // click / type target
    std::string label;               // click-label target (visible text or accessible name)
    std::string target;              // call target (handler::N or bind::name)
    std::vector<eval::Value> args;   // call arguments, in parameter order
    std::string text;                // type payload (the rest of the line, quote-decoded)
    std::uint32_t key = 0;           // key step: a ui::KeyCode
    std::int64_t advance_ms = 0;     // advance amount, reported verbatim (no clock moves)
    std::size_t line = 0;            // 1-based script line, for a parse error
};

// What one executed step did. `changed` names the state cells whose value
// differs from before the step, in snapshot order. `found` is false only
// for a click (by id or label) whose target no node carries; a call with
// no runnable body is `unrun`, never a miss.
struct TsxStepResult {
    std::size_t step = 0;
    std::string kind;
    bool found = true;
    bool dispatched = false;
    std::vector<std::string> ran;
    std::vector<std::string> unrun;
    // Why the first unrun handler could not run (a payload parameter, a
    // missing body, the budget), or empty. The session's own sentence.
    std::string unrun_reason;
    std::vector<std::string> changed;
    ui::StateSnapshot state; // the cells after the step
};

// The sandbox policy of a run (the GenUi spike's concepts, ADR-122): a
// source-byte cap checked before the front end parses anything, and a
// scene-node cap checked after the build. Both report the spike's own
// codes (`GENUI_LIMIT_SOURCE_BYTES`, `GENUI_LIMIT_NODES`) so a reader who
// knows the spike reads one vocabulary. `source_bytes` is the total of
// every source and stylesheet text; `scene_nodes` the built tree's count.
struct TsxSandboxLimits {
    std::size_t max_source_bytes = 64 * 1024;
    std::size_t max_scene_nodes = 2048;
};

// The caller's knobs for one run. Both are opt-in and off by default, so a
// plain run is byte-identical to the preview's: no budget is installed
// (the evaluator's unlimited default) and no sandbox cap is checked.
struct TsxRunOptions {
    eval::Evaluator::Budget budget;
    std::optional<TsxSandboxLimits> sandbox;
};

// One rendered node of the built tree, in preorder: what a script names.
// `ui_id` is the automation id a `click`/`type` step takes (0 when the
// node carries none); `text` is its paint text and `name` its
// `aria-label`, either of which a `click "<label>"` step resolves by.
struct TsxNodeInfo {
    std::string kind;
    std::uint64_t ui_id = 0;
    std::string text;
    std::string name;
};

// One run's outcome. `built` is false exactly when a diagnostic stopped
// the run (the front end, the sandbox, or the scene build); `state` then
// holds the pre-step cells when the session exists and an empty snapshot
// otherwise, `nodes` is empty, and `steps` is empty. `exit_code` is the
// CLI's verdict: 0 ran (an unrun handler alone is not a failure), 1 a
// diagnostic or no scene. `scene_nodes` is `nodes.size()`.
struct TsxRun {
    bool built = false;
    std::string module;
    std::string component;
    std::size_t scene_nodes = 0;
    std::vector<TsxNodeInfo> nodes;
    std::string build_error;
    std::vector<DiagnosticRecord> diagnostics;
    std::vector<TsxStepResult> steps;
    ui::StateSnapshot state;
    int exit_code = 1;
};

// The profile is defined in `tsx_profile.hpp`; this forward use keeps the
// run header free of the timing types.
struct TsxProfile;

// Runs one project: evaluate, build and settle the scene, then play
// `steps`. `profile`, when given, is filled with the stage timings
// (frontend / session / steps) even on a failed run, stages after the
// failure reading zero. The options' viewport and salt are the preview's.
[[nodiscard]] TsxRun run_tsx(const ProjectInput& project, const ScenePreviewOptions& options,
                             std::string_view component, const std::vector<TsxStep>& steps,
                             const TsxRunOptions& run_options, TsxProfile* profile = nullptr);

// The same run over one source file (`options.file`, `options.stylesheet`):
// a project of one, through the same `run_tsx`.
[[nodiscard]] TsxRun run_tsx_source(std::string_view text, const ScenePreviewOptions& options,
                                    std::string_view component,
                                    const std::vector<TsxStep>& steps,
                                    const TsxRunOptions& run_options,
                                    TsxProfile* profile = nullptr);

} // namespace tessera::compiler::codegen::cli
