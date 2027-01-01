// SPDX-License-Identifier: MIT
//
// `tessera new` (issue #77): the scaffolder's contract, proved without a compiler and without the
// network.
//
// The load-bearing assertions are the determinism ones. A generator that stamps a timestamp, an
// absolute path or a random id into its output still "works" on the machine that wrote it and rots
// everywhere else, so the test scaffolds the same project twice into two directories and compares
// every file byte-for-byte, then checks the whole tree for the things that break portability.
//
// Everything here runs in-process against `generator::run_new` and the real filesystem under the
// build tree (never %TEMP%: a confined sandbox denies a child process writing there).

#include "app_identity.hpp"
#include "new_project.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/harness/text_sink.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

struct Outcome {
    int code = 0;
    std::string out;
    std::string err;
};

// Builds the `string_view` argv of one run from owning strings, so no view outlives its text.
Outcome run(const std::vector<std::string>& args) {
    std::vector<std::string_view> views;
    views.reserve(args.size());
    for (const std::string& argument : args) {
        views.emplace_back(argument);
    }
    tessera::harness::StringSink out;
    tessera::harness::StringSink err;
    Outcome outcome;
    outcome.code = tessera::generator::run_new(views, out, err);
    outcome.out = out.str();
    outcome.err = err.str();
    return outcome;
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Every regular file below `root`, as sorted POSIX-relative paths. Empty when `root` is missing.
std::vector<std::string> tree(const fs::path& root) {
    std::vector<std::string> paths;
    if (!fs::is_directory(root)) {
        return paths;
    }
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (entry.is_regular_file()) {
            paths.push_back(fs::relative(entry.path(), root).generic_string());
        }
    }
    std::sort(paths.begin(), paths.end());
    return paths;
}

void reset(const fs::path& path) {
    std::error_code error;
    fs::remove_all(path, error);
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

bool has_file(const std::vector<std::string>& paths, std::string_view path) {
    return std::find(paths.begin(), paths.end(), path) != paths.end();
}

// The scratch root: `argv[1]`, which CMake points at the build tree. Never the source tree and
// never %TEMP% (a confined sandbox denies a write there, and a failed run must stay inspectable).
fs::path g_work_root = fs::current_path() / "new_project_work";

const fs::path& work_root() {
    return g_work_root;
} // A fresh project directory under the build tree, with its parents created and the leaf absent.
fs::path scratch(std::string_view relative) {
    const fs::path path = work_root() / fs::path(relative);
    reset(path);
    fs::create_directories(path.parent_path());
    return path;
}

// The documented layout of docs/guides/project-generator.md, restricted to what a scaffold can
// legitimately create: no `generated/` (build output) and no assets (licensed third-party files).
void check_layout(const fs::path& project, std::string_view label) {
    const std::vector<std::string> paths = tree(project);
    const std::string where = std::string(label) + ": ";
    check(has_file(paths, "tessera.json"), where + "tessera.json");
    check(has_file(paths, "CMakeLists.txt"), where + "CMakeLists.txt");
    check(has_file(paths, "CMakePresets.json"), where + "CMakePresets.json");
    check(has_file(paths, ".clang-format"), where + ".clang-format");
    check(has_file(paths, ".gitignore"), where + ".gitignore");
    check(has_file(paths, "README.md"), where + "README.md");
    check(has_file(paths, "src/main.cpp"), where + "src/main.cpp");
    check(has_file(paths, "src/App.hpp"), where + "src/App.hpp");
    check(has_file(paths, "src/App.cpp"), where + "src/App.cpp");
    check(has_file(paths, "assets/icon.svg"), where + "assets/icon.svg");
    check(has_file(paths, "ui/App.tsx"), where + "ui/App.tsx");
    check(has_file(paths, "ui/app.css"), where + "ui/app.css");
    check(has_file(paths, "ui/elements.json"), where + "ui/elements.json");
    check(!has_file(paths, "generated/App.g.hpp"), where + "no generated base is committed");
    check(!has_file(paths, ".git"), where + "no git repository initialised");
}

// The app and the framework must agree on the C/C++ runtime (ADR-012), and the framework's own
// setting is directory-scoped, so the project sets it before the framework is added. Without it
// the app links /MD objects against /MT framework libraries: LNK2038 after the whole build.
void check_runtime_library(const fs::path& project) {
    const std::string text = read_file(project / "CMakeLists.txt");
    const std::size_t runtime = text.find("set(CMAKE_MSVC_RUNTIME_LIBRARY");
    const std::size_t framework = text.find("add_subdirectory(${TESSERA_SOURCE_DIR}");
    check(runtime != std::string::npos, "CMakeLists.txt: the MSVC runtime library is set");
    check(framework != std::string::npos, "CMakeLists.txt: the framework is added");
    check(runtime < framework,
          "CMakeLists.txt: the runtime is chosen before the framework is added");
    check(contains(text, "MultiThreaded$<$<CONFIG:Debug>:Debug>"),
          "CMakeLists.txt: the static runtime, the framework's own value");
    check(contains(text, "--line-directives=$<IF:$<CONFIG:Debug>,on,off>"),
          "CMakeLists.txt: #line mapping is on in Debug builds and off in Release (issue #1843)");
}

// The entry point hands the generated `Path` assets to the window and to the capture, and builds
// for a module with no `Path` node (no `<ns>_vector_assets.hpp`) because the include is
// conditional.
void check_entry_point(const fs::path& project, std::string_view ns) {
    const std::string text = read_file(project / "src/main.cpp");
    const std::string header = std::string(ns) + "_vector_assets.hpp";
    check(contains(text, "#if __has_include(\"" + header + "\")"),
          "main.cpp: the vector assets header is a conditional include");
    check(contains(text, std::string(ns) + "::gen::vector_assets::bundle()"),
          "main.cpp: the generated bundle is taken from the module namespace");
    check(contains(text, "tessera::harness::encode_png(image)"),
          "main.cpp: --capture writes the PNG it reports");
    check(contains(read_file(project / "CMakeLists.txt"), "tessera_harness_image"),
          "CMakeLists.txt: the PNG encoder is linked");
    check(contains(text, "#include \"elements.g.hpp\"") &&
              contains(text, "gen::elements::manifests()") && contains(text, "ElementSceneHost"),
          "main.cpp: the generated element registry mounts through ElementSceneHost");
    const std::string cmake = read_file(project / "CMakeLists.txt");
    check(contains(cmake, "${GENERATED_DIR}/elements.g.hpp") &&
              contains(cmake, "${GENERATED_DIR}/elements.g.cpp") &&
              contains(cmake, "${GENERATED_DIR}/elements.d.ts") &&
              contains(cmake, "ui/elements.json") && contains(cmake, "tessera_element_scene"),
          "CMakeLists.txt: elements.g files compile, depend on ui/elements.json and link the "
          "element scene bridge");
    check(contains(text, "options.vector_bundles = &asset_composition;"),
          "main.cpp: the window gets the composed asset bundle");
    check(contains(text, "shot.vector_bundles = options.vector_bundles;"),
          "main.cpp: the capture gets the same composed bundle");
    check(contains(text, "tessera::app::capture_behaviors(shot, app);"),
          "main.cpp: the capture binds the app's behaviors");
    // ADR-082: a project whose packages carry add-on resources gets the composition without the
    // user editing main.cpp. The headers are conditional so a project with no add-on still builds.
    check(contains(text, "#if __has_include(\"" + std::string(ns) + "_add_on_stylesheets.hpp\")") &&
              contains(text, std::string(ns) + "_add_on::kEmbeddedStylesheets"),
          "main.cpp: the add-on stylesheet table joins the cascade when its header exists");
    check(contains(text, "#if __has_include(\"" + std::string(ns) + "_add_on_assets.hpp\")") &&
              contains(text, std::string(ns) + "_add_on_assets::bundle()"),
          "main.cpp: the add-on asset bundle composes when its header exists");
    check(contains(text, "tessera::ui::assets::ComposedAssetBundle"),
          "main.cpp: add-on and application assets share one composition");
    check(contains(text, "make_stylesheet()"),
          "main.cpp: the capture and the window share the composed stylesheet");
    // Issue #1942: the sheets are build-time tables, so the app parses no CSS at launch.
    check(contains(text, std::string(ns) + "::kStaticStylesheets") &&
              !contains(text, "compile_stylesheet") && !contains(text, "prepare_stylesheet") &&
              !contains(text, "app.css\")"),
          "main.cpp: the stylesheet comes from the build-time tables");
    check(contains(cmake, "ui/app.css)") && contains(cmake, "--stylesheets") &&
              contains(cmake, std::string(ns) + "_style_tables.hpp"),
          "CMakeLists.txt: the stylesheets are compiled into the style tables");
}

void check_manifest(const fs::path& project, std::string_view app_name, std::string_view ns,
                    bool expects_state) {
    const std::string text = read_file(project / "tessera.json");
    check(contains(text, "\"schemaVersion\": 3"), "tessera.json: schemaVersion 3");
    check(contains(text, "\"name\": \"" + std::string(app_name) + "\""), "tessera.json: app.name");
    check(contains(text, "\"namespace\": \"" + std::string(ns) + "\""), "tessera.json: namespace");
    check(contains(text, "\"entry\": \"ui/App.tsx\""), "tessera.json: entry names the TSX");
    check(contains(text, "\"sourceDirs\": [\"ui\"]"), "tessera.json: sourceDirs");
    check(contains(text, "\"outDir\": \"generated\""), "tessera.json: the spec default outDir");
    // The hook allowlist is the template's real hook set, so the compiler rejects a hook the
    // template never opted into instead of accepting it by omission.
    check(contains(text, "\"allowed\": [\"useState\"]") == expects_state,
          "tessera.json: the template's hook allowlist");
}

// What a reviewer would check by hand: no absolute path, no timestamp, no host separator, LF only.
//
// The separator check is about *paths*, so it looks at the generated file names for a backslash in
// every file, and at file *content* only outside C++ sources: a `.cpp` legitimately contains `\n`
// and `\"` escapes, and rejecting those would prove nothing about portability.
void check_portable(const fs::path& project) {
    for (const std::string& path : tree(project)) {
        check(path.find('\\') == std::string::npos, path + ": POSIX path separators only");
        const std::string text = read_file(project / path);
        const std::string where = path + ": ";
        check(text.find("C:\\") == std::string::npos, where + "no Windows absolute path");
        check(text.find("/home/") == std::string::npos, where + "no POSIX home path");
        check(text.find('\r') == std::string::npos, where + "LF line endings only");
        check(text.find("2026") == std::string::npos, where + "no timestamp");
        const bool cxx = path.ends_with(".cpp") || path.ends_with(".hpp");
        if (!cxx) {
            check(text.find('\\') == std::string::npos, where + "no backslash outside C++ escapes");
        }
    }
    // The source trees the compiler will see carry POSIX include paths, not host paths.
    check(read_file(project / "src/App.hpp").find("#include \"App.g.hpp\"") != std::string::npos,
          "src/App.hpp includes the generated base by bare name");
    check(
        contains(read_file(project / "src/App.hpp"), "extern template struct gen::AppBase<App>;") &&
            contains(read_file(project / "src/App.cpp"), "\ntemplate struct gen::AppBase<App>;"),
        "the generated base is compiled once, in src/App.cpp");
}

// Scaffold twice and compare. This is the assertion the whole design exists to satisfy.
void check_deterministic() {
    const fs::path first = scratch("one/hello-world");
    const fs::path second = scratch("two/hello-world");

    const Outcome left = run({first.string()});
    const Outcome right = run({second.string()});
    check(left.code == 0, "first scaffold succeeded: " + left.err);
    check(right.code == 0, "second scaffold succeeded: " + right.err);

    const std::vector<std::string> left_paths = tree(first);
    const std::vector<std::string> right_paths = tree(second);
    check(!left_paths.empty(), "the scaffold produced files");
    check(left_paths == right_paths, "the two trees hold the same files");
    for (const std::string& path : left_paths) {
        const std::string left_text = read_file(first / path);
        const std::string right_text = read_file(second / path);
        check(!left_text.empty(), "non-empty: " + path);
        check(left_text == right_text, "byte-identical: " + path);
    }
}

void check_refuses_non_empty() {
    const fs::path root = scratch("occupied");
    fs::create_directories(root);
    const fs::path keep = root / "notes.txt";
    {
        std::ofstream out(keep, std::ios::binary | std::ios::trunc);
        out << "a file the user already had\n";
    }

    const Outcome outcome = run({root.string()});
    check(outcome.code == 2, "a non-empty directory is a usage error (exit 2)");
    check(contains(outcome.err, "not empty"), "the refusal says the directory is not empty");
    check(fs::exists(keep), "the user's existing file survived");
    check(read_file(keep) == "a file the user already had\n", "the user's file is untouched");
    check(!fs::exists(root / "tessera.json"), "nothing was scaffolded into it");
}

void check_empty_directory_is_accepted() {
    const fs::path root = scratch("empty-target");
    fs::create_directories(root);
    const Outcome outcome = run({root.string()});
    check(outcome.code == 0, "an existing empty directory is scaffolded into: " + outcome.err);
    check(fs::exists(root / "tessera.json"), "the empty directory received the project");
}

void check_templates_differ() {
    const fs::path blank = scratch("tpl-blank/demo");
    const fs::path counter = scratch("tpl-counter/demo");
    const Outcome left = run({blank.string(), "--template", "blank"});
    const Outcome right = run({counter.string(), "--template", "counter"});
    check(left.code == 0, "blank scaffolded: " + left.err);
    check(right.code == 0, "counter scaffolded: " + right.err);
    check(read_file(blank / "ui/App.tsx") != read_file(counter / "ui/App.tsx"),
          "--template changes the UI source");
    check(read_file(blank / "tessera.json") != read_file(counter / "tessera.json"),
          "--template changes the hook allowlist");
    check(contains(read_file(counter / "ui/App.tsx"), "useState<int>"),
          "the counter template holds state");
    check(!contains(read_file(blank / "ui/App.tsx"), "useState"), "the blank template holds none");
    check(!contains(read_file(blank / "tessera.json"), "\"packages\""),
          "blank declares no package root");
    check_manifest(blank, "demo", "demo", false);
    check_manifest(counter, "demo", "demo", true);
    check_entry_point(blank, "demo");
    check_entry_point(counter, "demo");
    check_runtime_library(blank);
    check_runtime_library(counter);
    check_layout(counter, "counter layout");
}

// Issue #1062: the `settings` template imports the bundled library through the `packages` entry,
// stages it from the framework in CMake, and loads the library sheets and theme in main.cpp.
void check_settings_template() {
    const fs::path settings = scratch("tpl-settings/demo");
    const fs::path again = scratch("tpl-settings-again/demo");
    const Outcome made = run({settings.string(), "--template", "settings"});
    check(made.code == 0, "settings scaffolded: " + made.err);
    check(run({again.string(), "--template", "settings"}).code == 0, "settings scaffolded twice");
    for (const std::string& path : tree(settings)) {
        check(read_file(settings / path) == read_file(again / path),
              "settings byte-identical: " + path);
    }
    check_layout(settings, "settings layout");
    check_manifest(settings, "demo", "demo", true);
    check_entry_point(settings, "demo");
    check_runtime_library(settings);
    check_portable(settings);

    const std::string json = read_file(settings / "tessera.json");
    check(contains(json, "\"packages\": [\n    {\n      \"name\": \"tessera-ui\",\n      \"root\": "
                         "\"packages/tessera-ui\"\n    }\n  ]"),
          "tessera.json: the tessera-ui package root is project-relative");
    check(contains(read_file(settings / ".gitignore"), "packages/"),
          ".gitignore: the staged library is not committed");
    const std::string tsx = read_file(settings / "ui/App.tsx");
    for (const char* name :
         {"Heading", "Divider", "Spacer", "Stack", "Switch", "RadioGroup", "Radio", "Button"}) {
        check(contains(tsx, std::string("from \"tessera-ui/") + name + "\""),
              std::string("App.tsx imports ") + name + " from the package");
    }
    check(!contains(tsx, "./"), "App.tsx has no relative copy of a library component");
    const std::string cmake = read_file(settings / "CMakeLists.txt");
    check(contains(cmake, "tessera_sync_bundled_ui(\"${CMAKE_CURRENT_SOURCE_DIR}\"") &&
              !contains(cmake, "file(COPY"),
          "CMakeLists.txt: the package is staged from the framework");
    check(contains(cmake, "${GENERATED_DIR}/Heading.cpp"),
          "CMakeLists.txt: library components compile into the app");
    const std::string main_cpp = read_file(settings / "src/main.cpp");
    check(contains(main_cpp, "packages/tessera-ui/themes/instrument.theme.json"),
          "main.cpp: the theme loads");
    check(contains(cmake, "packages/tessera-ui/layout.css"),
          "CMakeLists.txt: the library sheets are compiled in");
    check(!contains(read_file(settings / "ui/app.css"), "#"), "app.css names no color literal");
}

// docs/specs/app-identity-v1.md: every template ships a display name, the default icon and a valid
// placeholder id; the window title follows the display name through the generated header.
void check_identity() {
    const fs::path root = scratch("identity/hello-world");
    check(run({root.string()}).code == 0, "identity scaffold");
    const std::string json = read_file(root / "tessera.json");
    check(contains(json, "\"displayName\": \"Hello World\""),
          "tessera.json: the title-cased display name");
    check(contains(json, "\"icon\": \"assets/icon.svg\""), "tessera.json: the icon path");
    check(contains(json, "\"id\": \"com.example.hello_world\""),
          "tessera.json: a valid placeholder id");
    check(!contains(json, "\"title\""),
          "tessera.json: window.title is left to default to displayName");
    check(read_file(root / "assets/icon.svg") == std::string(tessera::identity::default_icon_svg()),
          "assets/icon.svg is the default mark");
    check(read_file(root / "assets/icon.svg").size() < 2048, "the default mark is under 2 KB");

    const auto parsed = tessera::harness::parse_json(json);
    check(parsed.has_value(), "the scaffolded tessera.json parses");
    if (parsed) {
        tessera::identity::ParseResult identity = tessera::identity::read_app_identity(*parsed);
        tessera::identity::check_icon_files(identity.identity, root, identity.diagnostics);
        check(identity.ok() && identity.diagnostics.empty(),
              "the scaffolded identity validates, icon file included, with no warning");
        check(identity.identity.window_title == "Hello World",
              "the window title defaults to the display name");
    }

    const std::string main_cpp = read_file(root / "src/main.cpp");
    check(contains(main_cpp, "#include \"app_identity.g.hpp\"") &&
              contains(main_cpp, "hello_world::identity::kWindowTitle"),
          "main.cpp reads the window title from the generated identity header");
    check(!contains(main_cpp, "options.title = \"Hello"), "main.cpp holds no title literal");
    const std::string cmake = read_file(root / "CMakeLists.txt");
    check(contains(cmake, "tessera_identity_cli") && contains(cmake, "enable_language(RC)") &&
              contains(cmake, "/MANIFEST:NO") && contains(cmake, "app_identity.g.hpp"),
          "CMakeLists.txt generates the identity, embeds the Windows resources and drops the "
          "linker's own manifest");
    check(contains(cmake, "install(DIRECTORY ${IDENTITY_DIR}/linux/icons/"),
          "CMakeLists.txt installs the Linux icon theme entries");
    // Route A (an installed SDK) has no build-tree tool targets (issue #1137).
    check(contains(cmake, "set(TESSERA_CODEGEN Tessera::codegen_cli)") &&
              contains(cmake, "set(TESSERA_IDENTITY Tessera::identity_cli)") &&
              !contains(cmake, "$<TARGET_FILE:tessera_"),
          "CMakeLists.txt runs the host tools of the installed SDK on the find_package route");

    // A free-text title with an accent and a quote survives into valid JSON.
    const fs::path titled = scratch("identity-title/demo");
    const Outcome made = run({titled.string(), "--title", "H\xC3\xA9llo \"Q\" & Co"});
    check(made.code == 0, "an accented, quoted --title is accepted: " + made.err);
    const auto titled_json = tessera::harness::parse_json(read_file(titled / "tessera.json"));
    check(titled_json.has_value(), "tessera.json stays valid JSON");
    if (titled_json) {
        check(tessera::identity::read_app_identity(*titled_json).identity.display_name ==
                  "H\xC3\xA9llo \"Q\" & Co",
              "--title becomes app.displayName verbatim");
    }
    const fs::path refused = scratch("identity-bad/demo");
    const Outcome bad = run({refused.string(), "--title", std::string(65, 'x')});
    check(bad.code == 2 && contains(bad.err, "TESSERA_APP_DISPLAY_NAME_INVALID") &&
              !fs::exists(refused / "tessera.json"),
          "an over-long --title is refused before anything is written");
}

void check_usage() {
    check(run({}).code == 2, "no directory is a usage error");
    check(run({"x-app", "--template", "nope"}).code == 2, "an unknown template is a usage error");
    const Outcome bad = run({"Bad Name"});
    check(bad.code == 2, "an unusable app name is a usage error");
    check(contains(bad.err, "app.name"), "the error names the schema field");

    // A name with a `-` must produce a valid C++ namespace, not a `-` in an identifier.
    const fs::path dashed = scratch("dashed/hello-world");
    const Outcome outcome = run({dashed.string()});
    check(outcome.code == 0, "a dashed name is scaffolded: " + outcome.err);
    check_manifest(dashed, "hello-world", "hello_world", false);
    check(contains(read_file(dashed / "src/App.hpp"), "namespace hello_world"),
          "the developer class lives in the dashed name's namespace");
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        g_work_root = fs::path(argv[1]);
    }
    std::error_code error;
    fs::remove_all(work_root(), error);
    fs::create_directories(work_root(), error);

    check_deterministic();
    check_refuses_non_empty();
    check_empty_directory_is_accepted();
    check_templates_differ();
    check_settings_template();
    check_usage();
    check_identity();

    const fs::path blank = work_root() / "one" / "hello-world";
    check_layout(blank, "blank layout");
    check_manifest(blank, "hello-world", "hello_world", false);
    check_portable(blank);

    if (failures != 0) {
        tessera::testing::err() << "new_project: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "new_project: ok\n";
    return 0;
}
