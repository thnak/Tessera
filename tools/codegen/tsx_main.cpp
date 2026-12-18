// SPDX-License-Identifier: MIT

// tessera_tsx: run TSX in process (design-time interpreter) for profiling
// and runtime testing.
//
//   tessera_tsx FILE.tsx [--script F] [--profile] [--json] [--component NAME]
//                        [--salt S] [--budget BYTES,STEPS,DEPTH] [--sandbox]
//   tessera_tsx --project DIR [same options]
//
// It is a separate binary rather than a verb on `tessera_scene_preview` on
// purpose: that CLI's documents are byte-compared parity artifacts
// (scripts/ci/scene_snapshot_parity.py), so it must not gain a surface.
// This one reuses the same evaluation (`evaluate_project` +
// `PreviewSession`) and the parity step language, and reports what ran:
// state cells, per-step ran/unrun handlers, diagnostics, and (with
// `--profile`) per-stage wall times. Without `--script` it builds and
// settles once and reports the initial state.
//
// Exit codes mirror the sibling: 0 ran; 1 diagnostics or no scene (the
// document is still written, and every diagnostic is printed to stderr as
// `file:line:col: error CODE: message (hint: ...)`); 2 usage/setup. An
// unrun handler alone is NOT exit 1: a handler this slice cannot execute
// (a payload parameter, a budget refusal) is reported by name in the
// step's `unrun`, and the run still exits 0. There is no production
// semantics here: `bind::` native handlers without a preview body do
// nothing (the empty body runs and changes nothing), the developer's C++
// is never executed, and TSX reaches no filesystem, network or clock —
// clocks are manual (`advance` moves nothing; see the guide).

#include "diagnose.hpp"
#include "project_load.hpp"
#include "scene_failure.hpp"
#include "scene_preview.hpp"
#include "tsx_profile.hpp"
#include "tsx_report.hpp"
#include "tsx_run.hpp"
#include "tsx_steps.hpp"

#include <charconv>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

namespace cli = tessera::compiler::codegen::cli;

constexpr std::string_view kUsage =
    "usage: tessera_tsx FILE.tsx [options]\n"
    "       tessera_tsx --project DIR [options]\n"
    "\n"
    "  --project DIR      run the project folder (app.entry of its tessera.json); mutually\n"
    "                     exclusive with the FILE.tsx path\n"
    "  --script FILE      step script, one step per line (`-` for stdin): click <id|\"label\">,\n"
    "                     call <id> [arg...], type <id> \"text\", key <Enter|...>, advance <ms>,\n"
    "                     settle, snapshot, state (blank lines and `#` comments ignored)\n"
    "  --component NAME   the component to run (default: the entry's first)\n"
    "  --salt SALT        the project salt the ids are hashed with (default: preview; in\n"
    "                     project mode, app.namespace)\n"
    "  --size WxH         the layout viewport in logical pixels (default: 320x240)\n"
    "  --budget B,S[,D]   evaluator budget: max stored-value bytes, handler steps and\n"
    "                     expression depth per dispatch (0 = unlimited; defaults are the\n"
    "                     interpreted-unit contract: 65536,10000,128); a refused handler\n"
    "                     reports unrun\n"
    "  --sandbox          GenUi-style limits (ADR-122): sources over 64 KiB are refused before\n"
    "                     parsing (GENUI_LIMIT_SOURCE_BYTES) and scenes over 2048 nodes after\n"
    "                     the build (GENUI_LIMIT_NODES)\n"
    "  --profile          per-stage wall times (frontend = parse/analyse/lower/identity;\n"
    "                     session = sheet + build + first layout/settle; steps = the script),\n"
    "                     single run, microseconds; included in --json as `profile`\n"
    "  --json             machine-readable result to stdout (tsxVersion 1: module, component,\n"
    "                     built, sceneNodes, nodes, diagnostics, steps, state, profile?)\n"
    "\n"
    "Exit codes: 0 ran; 1 diagnostics or no scene; 2 usage/setup. An unrun handler alone is\n"
    "not exit 1: it is reported by name (step `unrun`/`unrunReason`) and the run exits 0.\n";

int usage_error(std::string_view message) {
    std::cerr << "tessera_tsx: " << message << "\n\n" << kUsage;
    return 2;
}

bool read_file(const std::string& path, std::string& out) {
    if (path == "-") {
        out.assign(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
        return true;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

// `WxH`, both positive finite (the sibling's rule).
bool parse_size(std::string_view text, float& width, float& height) {
    const std::size_t x = text.find('x');
    if (x == std::string_view::npos) {
        return false;
    }
    try {
        width = std::stof(std::string(text.substr(0, x)));
        height = std::stof(std::string(text.substr(x + 1)));
    } catch (const std::exception&) {
        return false;
    }
    return width > 0.0f && height > 0.0f && width <= 65535.0f && height <= 65535.0f;
}

bool parse_count(std::string_view text, std::size_t& out) {
    std::size_t value = 0;
    const auto [ptr, code] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (code != std::errc{} || ptr != text.data() + text.size()) {
        return false;
    }
    out = value;
    return true;
}

// `--budget BYTES[,STEPS[,DEPTH]]`: each field may be 0 (unlimited); a field the
// caller does not pass keeps the interpreted-unit contract default.
bool parse_budget(std::string_view text, cli::TsxRunOptions& options) {
    const std::size_t first = text.find(',');
    if (first == std::string_view::npos) {
        return parse_count(text, options.budget.max_value_bytes);
    }
    const std::size_t second = text.find(',', first + 1);
    const std::string_view steps = second == std::string_view::npos
                                       ? text.substr(first + 1)
                                       : text.substr(first + 1, second - first - 1);
    if (!parse_count(text.substr(0, first), options.budget.max_value_bytes) ||
        !parse_count(steps, options.budget.max_steps)) {
        return false;
    }
    if (second == std::string_view::npos) {
        return true;
    }
    return parse_count(text.substr(second + 1), options.budget.max_depth);
}

// The records a failed run prints, in the compiler's own spelling: the
// run's own diagnostics (sandbox refusals) first, then — for a front-end
// failure — the collected records the sibling prints, so the document
// and stderr name the same code. A scene-build refusal has no front-end
// record, so the build error is the one line.
void print_failures(const cli::TsxRun& run, const std::string& fallback_file) {
    for (const cli::DiagnosticRecord& record : run.diagnostics) {
        std::cerr << cli::format_record_line(record, fallback_file) << "\n";
    }
    if (!run.diagnostics.empty()) {
        return;
    }
    if (!run.build_error.empty()) {
        std::cerr << fallback_file << ": error: " << run.build_error << "\n";
    }
}

} // namespace

int main(int argc, char** argv) {
    std::string script_path;
    std::string component;
    std::string project_dir;
    std::string salt = "preview";
    bool salt_given = false;
    float width = 320.0f;
    float height = 240.0f;
    bool json = false;
    bool profile_requested = false;
    bool sandbox = false;
    cli::TsxRunOptions run_options;
    std::string input;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            std::cout << kUsage;
            return 0;
        }
        if (arg == "--json") {
            json = true;
            continue;
        }
        if (arg == "--profile") {
            profile_requested = true;
            continue;
        }
        if (arg == "--sandbox") {
            sandbox = true;
            continue;
        }
        if (arg == "--script" || arg == "--component" || arg == "--salt" || arg == "--size" ||
            arg == "--budget" || arg == "--project") {
            if (i + 1 >= argc) {
                return usage_error("`" + std::string(arg) + "` needs a value");
            }
            const std::string value(argv[++i]);
            if (arg == "--script") {
                script_path = value;
            } else if (arg == "--component") {
                component = value;
            } else if (arg == "--project") {
                if (!project_dir.empty()) {
                    return usage_error("one --project directory");
                }
                project_dir = value;
            } else if (arg == "--salt") {
                salt = value;
                salt_given = true;
            } else if (arg == "--budget") {
                if (!parse_budget(value, run_options)) {
                    return usage_error(
                        "`--budget` takes BYTES[,STEPS[,DEPTH]], for example 1024,100000");
                }
            } else if (!parse_size(value, width, height)) {
                return usage_error("`--size` takes WxH, for example 320x240");
            }
            continue;
        }
        if (!arg.empty() && arg.front() == '-') {
            return usage_error("unknown option `" + std::string(arg) + "`");
        }
        if (!input.empty()) {
            return usage_error("one input .tsx file");
        }
        input = std::string(arg);
    }

    const bool project_mode = !project_dir.empty();
    if (project_mode && !input.empty()) {
        return usage_error("--project and a FILE.tsx path are two inputs; give one");
    }
    if (!project_mode && input.empty()) {
        return usage_error("no input .tsx file (or --project DIR)");
    }
    if (sandbox) {
        run_options.sandbox = cli::TsxSandboxLimits{};
    }

    // Project mode loads the folder before any run work, so a bad config
    // is a setup error (exit 2) with the loader's own words, and the
    // entry/salt come from tessera.json (the sibling's rule).
    std::optional<cli::LoadedProject> loaded;
    if (project_mode) {
        auto result = cli::load_project_folder(project_dir, salt_given ? std::string_view(salt)
                                                                       : std::string_view{});
        if (!result) {
            std::cerr << "tessera_tsx: " << result.error().code << ": " << result.error().message
                      << "\n";
            return 2;
        }
        loaded = std::move(*result);
        salt = loaded->salt;
    }

    std::string source;
    if (!project_mode && !read_file(input, source)) {
        std::cerr << "tessera_tsx: cannot read `" << input << "`\n";
        return 2;
    }

    std::string script_text;
    if (!script_path.empty() && !read_file(script_path, script_text)) {
        std::cerr << "tessera_tsx: cannot read script `" << script_path << "`\n";
        return 2;
    }
    std::vector<cli::TsxStep> steps;
    if (!script_text.empty()) {
        std::string error;
        if (!cli::parse_tsx_script(script_text, steps, error)) {
            std::cerr << "tessera_tsx: " << error << "\n";
            return 2;
        }
    }

    cli::ScenePreviewOptions options;
    options.file = input;
    options.salt = salt;
    options.width = width;
    options.height = height;

    cli::TsxProfile profile;
    cli::TsxRun run = project_mode
                          ? cli::run_tsx(loaded->input(), options, component, steps, run_options,
                                         profile_requested ? &profile : nullptr)
                          : cli::run_tsx_source(source, options, component, steps, run_options,
                                                profile_requested ? &profile : nullptr);
    const std::optional<cli::TsxProfile> shown =
        profile_requested ? std::optional<cli::TsxProfile>(std::move(profile)) : std::nullopt;

    // A front-end failure's records join the run before serializing, so
    // the document and stderr name the same code (the sibling collects
    // them for stderr; here the document is the contract, so they ride
    // in it too). Single-file only: a project's records name their file
    // in the project diagnostics document the sibling prints instead.
    if (!project_mode && run.exit_code != 0 && run.diagnostics.empty() && !source.empty()) {
        std::vector<cli::DiagnosticRecord> records = cli::collect_source_diagnostics(source, input);
        if (!records.empty()) {
            run.diagnostics = std::move(records);
        }
    }

    // The document is the contract on both spellings; stderr carries the
    // failure lines, so a rejected source is never silent beside exit 1.
    std::cout << (json ? cli::tsx_run_json(run, shown) : cli::tsx_run_text(run, shown));
    if (run.exit_code != 0) {
        if (!run.diagnostics.empty()) {
            for (const cli::DiagnosticRecord& record : run.diagnostics) {
                std::cerr << cli::format_record_line(record, input) << "\n";
            }
        } else {
            print_failures(run, project_mode ? project_dir : input);
        }
        if (project_mode && run.diagnostics.empty()) {
            // The whole-project diagnostics document, in the compiler's
            // own spelling (the sibling's project paragraph).
            std::cerr << cli::diagnose_project(loaded->input());
        }
    }
    return run.exit_code;
}
