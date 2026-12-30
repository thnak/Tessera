// SPDX-License-Identifier: MIT

// One tessera_tsx run: evaluate a project (or one file, as a project of
// one), build and settle its scene in a PreviewSession, then play the
// script steps. The stage order is the preview's own (`evaluate_project`
// -> sheet preparation -> session construction), so this runner cannot
// disagree with `tessera_scene_preview` about what a source means; it only
// times the stages `--profile` names and applies each step.

#include "scene_evaluate.hpp"
#include "scene_layout.hpp"
#include "scene_stylesheet.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/text/secure_mask.hpp"
#include "tsx_profile.hpp"
#include "tsx_run.hpp"
#include "tsx_steps.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli {
namespace {

std::uint64_t elapsed_us(std::uint64_t begin_ns, std::uint64_t end_ns) {
    return end_ns >= begin_ns ? (end_ns - begin_ns) / 1000 : 0;
}

// Times the three profile stages around the real work. A stage after a
// failure reads zero (it never ran); the total is wall time for the whole
// run, glue included.
struct StageTimer {
    TsxClock clock;
    TsxProfile* profile = nullptr;
    std::uint64_t started = 0;
    std::uint64_t stage_begin = 0;
    bool frontend_done = false;
    bool session_done = false;

    void start() {
        started = tsx_now_ns(clock);
        stage_begin = started;
    }
    void stamp(const char* stage) {
        const std::uint64_t now = tsx_now_ns(clock);
        if (profile != nullptr) {
            profile->stages.push_back(TsxStageTime{stage, elapsed_us(stage_begin, now)});
        }
        stage_begin = now;
    }
    void finish() {
        // Stages that never ran still appear, at zero, so a failed profile
        // has the same shape as a good one.
        static constexpr const char* kStages[] = {"frontend", "session", "steps"};
        if (profile != nullptr) {
            for (const char* stage : kStages) {
                bool seen = false;
                for (const TsxStageTime& entry : profile->stages) {
                    seen = seen || entry.stage == stage;
                }
                if (!seen) {
                    profile->stages.push_back(TsxStageTime{stage, 0});
                }
            }
            profile->total_microseconds = elapsed_us(started, tsx_now_ns(clock));
        }
    }
};

// The sandbox pre-check: the spike's source-bytes cap over every text the
// run will parse (sources and stylesheets). Nullopt means within the cap.
std::optional<DiagnosticRecord> source_bytes_refusal(const ProjectInput& project,
                                                     std::size_t limit) {
    std::size_t total = 0;
    for (const ProjectFile& file : project.sources) {
        total += file.text.size();
    }
    for (const ProjectFile& file : project.stylesheets) {
        total += file.text.size();
    }
    if (total <= limit) {
        return std::nullopt;
    }
    DiagnosticRecord record;
    record.code = "GENUI_LIMIT_SOURCE_BYTES";
    record.message =
        std::to_string(total) + " bytes exceed the " + std::to_string(limit) + " byte limit";
    return record;
}

// The rendered nodes of the built tree, in preorder: the listing a script
// author reads to learn the automation ids and labels a step can name.
std::vector<TsxNodeInfo> list_rendered(const ui::Node& node) {
    std::vector<TsxNodeInfo> out;
    if (!node.rendered()) {
        return out;
    }
    TsxNodeInfo info;
    info.kind = std::string(node.element_kind().name());
    info.ui_id = node.automation_id();
    if (const std::optional<ui::PaintData>& data = node.paint_data()) {
        info.text = node.secret_text() ? ui::text::mask_secure_text(data->text) : data->text;
    }
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == "aria-label") {
            info.name = attribute.value;
            break;
        }
    }
    out.push_back(std::move(info));
    for (const auto& child : node.children()) {
        std::vector<TsxNodeInfo> below = list_rendered(*child);
        out.insert(out.end(), std::make_move_iterator(below.begin()),
                   std::make_move_iterator(below.end()));
    }
    return out;
}

} // namespace

TsxRun run_tsx(const ProjectInput& project, const ScenePreviewOptions& options,
               std::string_view component, const std::vector<TsxStep>& steps,
               const TsxRunOptions& run_options, TsxProfile* profile) {
    TsxRun run;
    StageTimer timer{tsx_steady_clock(), profile, 0, 0, false, false};
    timer.start();

    if (run_options.sandbox.has_value()) {
        if (auto refused = source_bytes_refusal(project, run_options.sandbox->max_source_bytes)) {
            run.diagnostics.push_back(std::move(*refused));
            timer.finish();
            return run;
        }
    }

    // frontend: parse + analyse + lower + identity (`evaluate_project`).
    auto evaluated = evaluate_project(project, options.salt, component);
    if (!evaluated) {
        run.build_error = evaluated.error().detail;
        timer.stamp("frontend");
        timer.finish();
        return run;
    }
    run.module = evaluated->module.name;
    const ir::Component& chosen = evaluated->selected();
    run.component = chosen.name;
    timer.stamp("frontend");

    // session begins: the sheets the program imports, resolved against
    // the preview's simulated device — the same choice `run_input_script`
    // makes, so a scripted click resolves style against the shown sheet.
    SceneMetrics environment_metrics;
    environment_metrics.width = options.width;
    environment_metrics.height = options.height;
    environment_metrics.dpi_scale = options.dpi_scale;
    environment_metrics.posture = options.posture;
    const ui::style::StyleEnvironment environment = preview_environment(environment_metrics);
    PreviewSheets prepared_sheets = prepare_preview_sheets(evaluated->sheets);
    apply_project_theme(prepared_sheets.prepared, project);
    const ui::style::CompiledStyleSheet sheet = prepared_sheets.prepared.resolve(
        preview_media_context(options.width, options.height, options.dpi_scale, options.posture),
        &environment);

    // The session borrows the module and the sheet, both kept alive here.
    // Construction seeds the scope, builds the scene, binds handlers,
    // lays the tree out and settles it: one stage, labelled `session`.
    PreviewSession::Options session_options;
    session_options.width = options.width;
    session_options.height = options.height;
    session_options.dpi_scale = options.dpi_scale;
    session_options.posture = options.posture;
    session_options.messages = evaluated->messages.get();
    session_options.budget = run_options.budget;
    PreviewSession session(evaluated->module, chosen, sheet, session_options);
    run.state = session.state();
    if (!session.built()) {
        run.build_error = session.build_error();
        if (run_options.sandbox.has_value()) {
            // The sandbox names the build refusal it stopped at; without
            // it the build error is the report (the CLI prints it).
            DiagnosticRecord record;
            record.code = "GENUI_BUILD";
            record.message = session.build_error();
            run.diagnostics.push_back(std::move(record));
        }
        timer.stamp("session");
        timer.finish();
        return run;
    }
    run.built = true;
    run.nodes = list_rendered(session.root());
    run.scene_nodes = run.nodes.size();
    if (run_options.sandbox.has_value() && run.scene_nodes > run_options.sandbox->max_scene_nodes) {
        DiagnosticRecord record;
        record.code = "GENUI_LIMIT_NODES";
        record.message = std::to_string(run.scene_nodes) + " nodes exceed the " +
                         std::to_string(run_options.sandbox->max_scene_nodes) + " node limit";
        run.diagnostics.push_back(std::move(record));
        run.built = false; // the sandbox refused the tree; no steps ran
        timer.stamp("session");
        timer.finish();
        return run;
    }
    timer.stamp("session");

    // steps: the script, one dispatch each.
    execute_tsx_steps(session, steps, run.steps);
    if (!run.steps.empty()) {
        run.state = run.steps.back().state;
    }
    timer.stamp("steps");
    timer.finish();
    run.exit_code = 0;
    return run;
}

TsxRun run_tsx_source(std::string_view text, const ScenePreviewOptions& options,
                      std::string_view component, const std::vector<TsxStep>& steps,
                      const TsxRunOptions& run_options, TsxProfile* profile) {
    const std::string file(options.file.empty() ? std::string_view("ui/Preview.tsx")
                                                : options.file);
    const std::array<ProjectFile, 1> sources{{{file, text}}};
    const std::array<ProjectFile, 1> sheets{{{options.stylesheet_file, options.stylesheet}}};
    ProjectInput project{sources, sheets, file};
    project.theme_asset = options.theme_asset;
    project.theme_id = options.theme_id;
    return run_tsx(project, options, component, steps, run_options, profile);
}

} // namespace tessera::compiler::codegen::cli
