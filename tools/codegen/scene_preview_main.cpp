// SPDX-License-Identifier: MIT

// tessera_scene_preview: the native half of the scene parity gates (issue #166, P2, and issue #168,
// P4, of docs/design/reference-equantic-ui.md section 7.4).
//
//   tessera_scene_preview --scene-json OUT FILE.tsx [--component NAME] [--salt SALT]
//   tessera_scene_preview --input-json OUT --script SCRIPT FILE.tsx [--component NAME] [--salt
//   SALT]
//   tessera_scene_preview --scene-json OUT --project DIR [--salt SALT]
//   tessera_scene_preview --input-json OUT --script SCRIPT --project DIR [--salt SALT]
//
// Both modes run the same in-memory evaluation the browser module exports
// (`scene_evaluate.cpp` + `scene_session.cpp`), so each gate compares two artifacts instead of two
// implementations:
//   * `--scene-json` writes the canonical UiSnapshot document of docs/specs/automation-ids-v1.md
//     section 5.2, which scripts/ci/scene_snapshot_parity.py compares byte for byte;
//   * `--input-json --script` applies a script of clicks through the engine's own input router and
//     writes the state cells after every step, which scripts/ci/scene_input_parity.py compares.
//
// The viewport is the preview's fixed 320x240: the Wasm export hardcodes it, so the native side
// must use the same rectangle or the two would lay out different trees. `--salt` defaults to the
// same `preview` the module uses, for the same reason (the salt feeds every `uiId`).
//
// `--project DIR` is the folder spelling of the same two modes: the entry is `app.entry` of the
// folder's tessera.json and the salt is `app.namespace` (unless `--salt` overrides), loaded by
// the shared folder loader (`project_load.cpp`) -- the same loader `tessera_preview --project`
// and the MCP folder tools use, so a folder previews identically on every surface. It is mutually
// exclusive with the FILE.tsx path and with the single-file spellings (`--file`, `--stylesheet`,
// `--theme`, `--theme-id`): in project mode the folder names its own stylesheet and theme.
//
// Exit codes: 0 document written; 1 the source produced no scene (the document is still written, so
// a caller can see what it got, and every diagnostic is printed to stderr as
// `file:line:col: error CODE: message (hint: ...)`); 2 usage/setup.
//
// It is a separate executable rather than a verb on `tessera_codegen` on purpose: that CLI is the
// target the Wasm-compiler lane builds (docs/design/compiler-wasm.md section 2), and linking the
// engine (the layout engine, the text stack, the stylesheet engine) into it would drag the whole UI
// into the P0 Wasm artifact. The driver is shared instead of the binary.

#include "diagnose.hpp"
#include "project_load.hpp"
#include "scene_failure.hpp"
#include "scene_interaction.hpp"
#include "scene_prepare.hpp"
#include "scene_preview.hpp"
#include "tessera/hal/fold_posture.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

namespace {

constexpr std::string_view kUsage =
    "usage: tessera_scene_preview --scene-json OUT|FILE.tsx [options] FILE.tsx\n"
    "       tessera_scene_preview --input-json OUT --script SCRIPT [options] FILE.tsx\n"
    "       tessera_scene_preview --scene-json OUT [options] --project DIR\n"
    "       tessera_scene_preview --input-json OUT --script SCRIPT [options] --project DIR\n"
    "\n"
    "  --scene-json OUT   write the canonical scene snapshot document to OUT (`-` for stdout)\n"
    "  --input-json OUT   write the input-script result document to OUT (`-` for stdout)\n"
    "  --project DIR      preview the project folder (app.entry of its tessera.json); mutually\n"
    "                     exclusive with the FILE.tsx path and with --file/--stylesheet/--theme/\n"
    "                     --theme-id\n"
    "  --script FILE      the input script: one `click <automationId>` step per line (`-` for "
    "stdin)\n"
    "  --component NAME   the component to preview (default: the first in the file)\n"
    "  --file NAME        the project-relative source name the ids are hashed with (default: the\n"
    "                     input path with POSIX separators); the browser module passes the same\n"
    "                     name, and the source path is an input to every uiId, so the parity gate\n"
    "                     must give both sides one spelling (single-file only)\n"
    "  --salt SALT        the project salt the ids are hashed with (default: preview; in project\n"
    "                     mode, app.namespace)\n"
    "  --size WxH         the layout viewport in logical pixels (default: 320x240)\n"
    "  --fold POSTURE     simulate a foldable posture: flat, book (half-opened, vertical hinge)\n"
    "                     or tabletop (half-opened, horizontal hinge). Default: no fold. This is\n"
    "                     the native half of the studio's foldable control (issue #408):\n"
    "                     `tessera_scene_json_folded` passes the same value to the same driver, "
    "so\n"
    "                     a posture's snapshot can be compared across the two.\n"
    "  --stylesheet FILE  the author stylesheet (issue #390), the page's second textarea (`-` for\n"
    "                     stdin). Filed as the virtual file ui/Preview.css, so a source's\n"
    "                     `import \"./Preview.css\";` resolves to it. When given, it REPLACES the\n"
    "                     preview's built-in sheet; without it, the built-in sheet is the "
    "fallback (single-file only).\n"
    "                     This is the native half of author CSS: the same text the page sends to\n"
    "                     `tessera_scene_json_styled` produces the same document here.\n"
    "  --theme FILE       the project theme asset (assets.theme, issue #1193): the active theme's\n"
    "                     tokens apply as the theme origin, so var(--token) resolves as in the\n"
    "                     canvas. Native half of the scene module's staged theme (single-file "
    "only).\n"
    "  --theme-id ID      the active theme (default: the asset's start theme; single-file only)\n"
    "\n"
    "Exit codes: 0 document written; 1 no scene (an empty `nodes` array); 2 usage/setup.\n";

int usage_error(std::string_view message) {
    std::cerr << "tessera_scene_preview: " << message << "\n\n" << kUsage;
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

// `WxH`, both positive finite. The preview's viewport is what the layout and the fitted window
// agree on, so a malformed size is a usage error rather than a silent default.
bool parse_size(std::string_view text, float& width, float& height) {
    const std::size_t x = text.find('x');
    if (x == std::string_view::npos) {
        return false;
    }
    try {
        const std::string left(text.substr(0, x));
        const std::string right(text.substr(x + 1));
        width = std::stof(left);
        height = std::stof(right);
    } catch (const std::exception&) {
        return false;
    }
    return width > 0.0f && height > 0.0f && width <= 65535.0f && height <= 65535.0f;
}

bool write_document(const std::string& output, const std::string& document) {
    if (output == "-") {
        std::cout << document;
        return true;
    }
    std::ofstream out(output, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out << document;
    return static_cast<bool>(out);
}

} // namespace

int main(int argc, char** argv) {
    namespace cli = tessera::compiler::codegen::cli;

    std::string scene_output;
    std::string input_output;
    std::string script_path;
    std::string component;
    std::string project_file;
    std::string project_dir;
    std::string stylesheet_path;
    std::string theme_path;
    std::string theme_id;
    std::string salt = "preview";
    bool salt_given = false;
    float width = 320.0f;
    float height = 240.0f;
    tessera::hal::FoldPosture posture = tessera::hal::FoldPosture::None;
    std::string input;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            std::cout << kUsage;
            return 0;
        }
        if (arg == "--scene-json" || arg == "--input-json" || arg == "--script" ||
            arg == "--component" || arg == "--salt" || arg == "--size" || arg == "--file" ||
            arg == "--fold" || arg == "--stylesheet" || arg == "--theme" || arg == "--theme-id" ||
            arg == "--project") {
            if (i + 1 >= argc) {
                return usage_error("`" + std::string(arg) + "` needs a value");
            }
            const std::string value(argv[++i]);
            if (arg == "--scene-json") {
                scene_output = value;
            } else if (arg == "--input-json") {
                input_output = value;
            } else if (arg == "--script") {
                script_path = value;
            } else if (arg == "--component") {
                component = value;
            } else if (arg == "--file") {
                project_file = value;
            } else if (arg == "--stylesheet") {
                stylesheet_path = value;
            } else if (arg == "--theme") {
                theme_path = value;
            } else if (arg == "--theme-id") {
                theme_id = value;
            } else if (arg == "--project") {
                if (!project_dir.empty()) {
                    return usage_error("one --project directory");
                }
                project_dir = value;
            } else if (arg == "--salt") {
                salt = value;
                salt_given = true;
            } else if (arg == "--fold") {
                const std::optional<tessera::hal::FoldPosture> parsed =
                    tessera::hal::parse_fold_posture(value);
                if (!parsed) {
                    return usage_error("`--fold` takes flat, book or tabletop, got `" + value +
                                       "`");
                }
                posture = *parsed;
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

    if (scene_output.empty() == input_output.empty()) {
        return usage_error("exactly one of --scene-json and --input-json is required");
    }
    if (input_output.empty() != script_path.empty()) {
        return usage_error("--input-json needs --script, and --script needs --input-json");
    }
    const bool project_mode = !project_dir.empty();
    if (project_mode && !input.empty()) {
        return usage_error("--project and a FILE.tsx path are two inputs; give one");
    }
    if (project_mode && (!project_file.empty() || !stylesheet_path.empty() || !theme_path.empty() ||
                         !theme_id.empty())) {
        return usage_error("--file, --stylesheet, --theme and --theme-id are single-file "
                           "options; --project reads the folder's own files");
    }
    if (!project_mode && input.empty()) {
        return usage_error("no input .tsx file (or --project DIR)");
    }

    // Project mode loads the folder before any document work, so a bad config is a setup error
    // (exit 2) with the loader's own words, and the entry/salt come from tessera.json.
    std::optional<cli::LoadedProject> loaded;
    if (project_mode) {
        auto result = cli::load_project_folder(project_dir, salt_given ? std::string_view(salt)
                                                                       : std::string_view{});
        if (!result) {
            std::cerr << "tessera_scene_preview: " << result.error().code << ": "
                      << result.error().message << "\n";
            return 2;
        }
        loaded = std::move(*result);
        salt = loaded->salt;
    }

    std::string source;
    if (!project_mode && !read_file(input, source)) {
        std::cerr << "tessera_scene_preview: cannot read `" << input << "`\n";
        return 2;
    }

    cli::ScenePreviewOptions options;
    options.file = project_file.empty() ? std::string_view(input) : std::string_view(project_file);
    options.salt = salt;
    options.width = width;
    options.height = height;
    options.posture = posture;
    // The author stylesheet (issue #390). Read like the source, so `--stylesheet -` takes it from
    // stdin and the parity script can drive both sides with one string. Its text has to outlive
    // `options`, which borrows it.
    std::string stylesheet;
    if (!stylesheet_path.empty() && !read_file(stylesheet_path, stylesheet)) {
        std::cerr << "tessera_scene_preview: cannot read `" << stylesheet_path << "`\n";
        return 2;
    }
    options.stylesheet = stylesheet;
    std::string theme_asset;
    if (!theme_path.empty() && !read_file(theme_path, theme_asset)) {
        std::cerr << "tessera_scene_preview: cannot read '" << theme_path << "'\n";
        return 2;
    }
    options.theme_asset = theme_asset;
    options.theme_id = theme_id;

    // The project input is taken after every move of `loaded` above, so its spans view the
    // strings at their final addresses; single-file mode keeps the text path unchanged.
    std::string document;
    if (!input_output.empty()) {
        std::string script;
        if (!read_file(script_path, script)) {
            std::cerr << "tessera_scene_preview: cannot read script `" << script_path << "`\n";
            return 2;
        }
        document = project_mode
                       ? cli::scene_input_document(loaded->input(), options, component, script)
                       : cli::scene_input_document(source, options, component, script);
    } else {
        document = project_mode ? cli::scene_preview_document(loaded->input(), options, component)
                                : cli::scene_preview_document(source, options, component);
    }

    const std::string& output = !input_output.empty() ? input_output : scene_output;
    // A document with no nodes is a successful write of a failed preview: exit 1 says "the source
    // produced no scene" while the bytes still land where the caller asked, the way
    // `--diagnostics-json` writes a document on a failed run.
    const bool produced_scene = document.find("\"nodes\":[]") == std::string::npos &&
                                document.find("\"error\":") == std::string::npos;
    if (!write_document(output, document)) {
        std::cerr << "tessera_scene_preview: cannot write `" << output << "`\n";
        return 2;
    }
    if (!produced_scene) {
        // The document stays the machine contract (stdout/file, exit 1); this is the person's: each
        // diagnostic on stderr, so a rejected source (`useState<number>(0)`) is never silent.
        if (project_mode) {
            // The whole-project diagnostics document, in the compiler's own spelling: the
            // failing file is named there, which a single-file failure line cannot know.
            std::cerr << cli::diagnose_project(loaded->input());
        } else {
            const std::string reason = cli::prepare_scene(source, options, component).error;
            std::cerr << cli::scene_failure_text(source, input, reason);
        }
    }
    return produced_scene ? 0 : 1;
}
