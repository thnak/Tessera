// SPDX-License-Identifier: MIT
//
// The loud half of a rejected source (owner decision: bare `number` is an explicit rule).
// `useState<number>(0)` used to make the native preview CLIs exit 1 with an empty `nodes` array and
// print nothing. These cases pin that:
//
//   * the compiler diagnostic for `number` carries the code, the span of the `number` token and an
//     `int`/`float` hint, and the two accepted spellings (`useState(0)`, `useState<int>(0)`) are
//     clean;
//   * `scene_failure_text()` renders it as `file:line:col: error CODE: message (hint: ...)`;
//   * when a CLI path is given, the real `tessera_scene_preview` prints exactly that on stderr,
//   exits
//     1, and still writes the empty document (the stdout/file and exit-code contract is unchanged);
//   * `--project DIR` loads the folder through the shared loader: its document is byte-identical
//     to the direct driver's over the loaded project, and a mutual-exclusion spelling is usage
//     (exit 2), never a silent pick.

#include "diagnose.hpp"
#include "project_load.hpp"
#include "scene_failure.hpp"
#include "scene_preview.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#if !defined(_WIN32)
#include <sys/wait.h>
#endif
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace fs = std::filesystem;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_eq(const std::string& actual, const std::string& expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

std::string counter_source(std::string_view hook) {
    return "export function Counter() {\n"
           "  const [count, setCount] = " +
           std::string(hook) +
           ";\n"
           "  return <View><Text>{count}</Text></View>;\n"
           "}\n";
}

constexpr std::string_view kExpectedLine =
    "ui/Counter.tsx:2:38: error TESSERA_JSX_TYPE_NUMBER: bare `number` is not a Tessera type "
    "(hint: `count` is likely a whole number: write `int`)\n";

[[maybe_unused]] std::string read_file(const fs::path& path) { // unused where the CLI cannot run
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    std::string out = text.str();
    // A Windows text-mode stream wrote CRLF; the contract is the lines, not the platform's ending.
    out.erase(std::remove(out.begin(), out.end(), static_cast<char>(13)), out.end());
    return out;
}

void diagnostic_cases() {
    const std::string bad = counter_source("useState<number>(0)");
    const auto records = cli::collect_source_diagnostics(bad, "ui/Counter.tsx");
    check(records.size() == 1, "`useState<number>(0)` reports exactly one diagnostic");
    if (records.size() == 1) {
        const cli::DiagnosticRecord& record = records.front();
        check_eq(record.code, "TESSERA_JSX_TYPE_NUMBER", "the code is the stable one");
        check_eq(record.severity, "error", "it is an error, not a warning");
        check(record.span.line == 2 && record.span.column == 38, "the span is the `number` token");
        check(record.span.length == 6, "the span covers the six bytes of `number`");
        check(record.suggestion.find("`int`") != std::string::npos,
              "the hint names the Tessera type the name suggests");
    }

    // The Studio's diagnostics module serializes the same records (`diagnose_source`), so its
    // Problems panel receives this code, span and suggestion (scripts/ci/preview_problems.mjs reads
    // that shape).
    const std::string document = cli::diagnose_source(bad, "ui/Counter.tsx");
    // The writer pretty-prints, so compare with the whitespace removed (the suggestion is checked
    // raw).
    std::string compact;
    for (const char c : document) {
        if (std::isspace(static_cast<unsigned char>(c)) == 0) {
            compact += c;
        }
    }
    check(compact.find("\"code\":\"TESSERA_JSX_TYPE_NUMBER\"") != std::string::npos,
          "the diagnostics document carries the code");
    check(compact.find("\"column\":38") != std::string::npos &&
              compact.find("\"line\":2") != std::string::npos,
          "the diagnostics document carries the span");
    check(document.find("write `int`") != std::string::npos,
          "the diagnostics document carries the suggestion");

    check_eq(cli::scene_failure_text(bad, "ui/Counter.tsx", "unused"), std::string(kExpectedLine),
             "the printed line is file:line:col: error CODE: message (hint: ...)");

    check(cli::collect_source_diagnostics(counter_source("useState(0)"), "ui/Counter.tsx").empty(),
          "inference (`useState(0)`) is accepted");
    check(cli::collect_source_diagnostics(counter_source("useState<int>(0)"), "ui/Counter.tsx")
              .empty(),
          "a Tessera type hint (`useState<int>(0)`) is accepted");
    check(cli::collect_source_diagnostics(counter_source("useState<float>(0)"), "ui/Counter.tsx")
              .empty(),
          "`useState<float>(0)` is accepted");

    // No front-end diagnostic (a later-stage failure) still prints one line, never nothing.
    check_eq(cli::scene_failure_text(counter_source("useState(0)"), "a.tsx", "layout broke"),
             "a.tsx: error: layout broke" + std::string(1, 10),
             "the fallback line carries the scene error");

    cli::DiagnosticRecord bare;
    bare.code = "TESSERA_X";
    bare.message = "no place";
    check_eq(cli::format_record_line(bare, "f.tsx"), "f.tsx: error TESSERA_X: no place",
             "a record without a span prints the fallback file and no hint clause");
}

#if !defined(TESSERA_CLI_TESTS_NO_SUBPROCESS)
int run_cli(const fs::path& cli_path, const std::string& arguments, const fs::path& log) {
#ifdef _WIN32
    // cmd strips a leading quote from the whole /c command, so invoke through `call`.
    const std::string prefix = "call ";
#else
    const std::string prefix;
#endif
    const std::string command = prefix + "\"" + cli_path.string() + "\" " + arguments + " > \"" +
                                (log.parent_path() / "stdout.log").string() + "\" 2> \"" +
                                log.string() + "\"";
    const int status = std::system(command.c_str());
#ifdef _WIN32
    return status;
#else
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

void cli_case(const fs::path& cli_path, const fs::path& work) {
    std::error_code error;
    fs::remove_all(work, error);
    fs::create_directories(work / "ui");
    const fs::path source = work / "ui" / "Counter.tsx";
    {
        std::ofstream out(source, std::ios::binary | std::ios::trunc);
        out << counter_source("useState<number>(0)");
    }
    const fs::path document = work / "scene.json";
    const fs::path stderr_log = work / "stderr.log";
    const int exit_code = run_cli(cli_path,
                                  "--scene-json \"" + document.string() +
                                      "\" --file ui/Counter.tsx \"" + source.string() + "\"",
                                  stderr_log);
    check(exit_code == 1, "the CLI keeps exit code 1 for a source with no scene");
    check(read_file(document).find("\"nodes\":[]") != std::string::npos,
          "the empty document is still written");
    // The CLI names the file by the path it was given (the document's ids use --file instead).
    std::string expected(kExpectedLine);
    expected.replace(0, std::string_view("ui/Counter.tsx").size(), source.string());
    check_eq(read_file(stderr_log), expected,
             "the CLI prints the diagnostic to stderr and nothing else");
    check(read_file(work / "stdout.log").empty(), "stdout stays empty when a file is the output");
}

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

// `--project DIR`: the document the CLI writes over a folder is byte-identical to the direct
// driver's over the same loaded project (entry and salt from tessera.json, a package import
// through its root), and naming both inputs is a usage error.
void cli_project_case(const fs::path& cli_path, const fs::path& work) {
    std::error_code error;
    const fs::path root = work / "project";
    fs::remove_all(root, error);
    write_file(root / "tessera.json", R"({"app":{"entry":"ui/App.tsx","namespace":"failure.demo"},)"
                                      R"("packages":[{"name":"mykit","root":"packages/mykit"}]})");
    write_file(root / "ui/App.tsx", "import { Widget } from \"mykit/Widget\";\n"
                                    "export function App(): Node {\n"
                                    "  return (<View><Text>Preview</Text><Widget /></View>);\n"
                                    "}\n");
    write_file(root / "packages/mykit/Widget.tsx",
               "export function Widget(): Node {\n  return (<Button>Go</Button>);\n}\n");

    auto loaded = cli::load_project_folder(root);
    check(loaded.has_value(), "the folder loads for the CLI project case");
    if (!loaded) {
        return;
    }
    cli::ScenePreviewOptions options;
    options.salt = loaded->salt;
    const std::string expected = cli::scene_preview_document(loaded->input(), options);
    check(expected.find("\"nodes\":[]") == std::string::npos,
          "the loaded project produces a scene (the comparison is not vacuous)");

    const fs::path document = work / "scene.json";
    const fs::path stderr_log = work / "stderr.log";
    const int exit_code = run_cli(
        cli_path, "--scene-json \"" + document.string() + "\" --project \"" + root.string() + "\"",
        stderr_log);
    check(exit_code == 0, "the CLI project mode exits 0");
    check_eq(read_file(document), expected,
             "the CLI project document is byte-identical to the driver's");
    check(read_file(stderr_log).empty(), "a good project prints nothing on stderr");

    write_file(work / "both.tsx", "export function Both(): Node { return <View />; }\n");
    const int both_code = run_cli(cli_path,
                                  "--scene-json \"" + document.string() + "\" --project \"" +
                                      root.string() + "\" \"" + (work / "both.tsx").string() + "\"",
                                  stderr_log);
    check(both_code == 2, "--project with a FILE.tsx path is a usage error");
}
#endif

} // namespace

int main(int argc, char** argv) {
    diagnostic_cases();
#if !defined(TESSERA_CLI_TESTS_NO_SUBPROCESS)
    if (argc == 3) {
        cli_case(fs::path(argv[1]).make_preferred(), fs::path(argv[2]));
        cli_project_case(fs::path(argv[1]).make_preferred(), fs::path(argv[2]) / "project-case");
    } else {
        tessera::testing::out() << "scene_failure_tests: no CLI given, subprocess case skipped\n";
    }
#else
    (void)argc;
    (void)argv;
#endif
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "scene_failure_tests: ok\n";
    return 0;
}
