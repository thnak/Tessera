// SPDX-License-Identifier: MIT

// Import safety of the codegen CLI: a stylesheet import can no longer read a file outside the
// project root (issue #1509), and an import chain deeper than the compiler's budget fails with a
// diagnostic instead of recursing until the stack overflows (issue #1520).
//
// Runs the real `cli::run()` in process over tiny fixture projects, like `codegen_locales_emit`:
// no subprocess and no %TEMP%, so it works in a confined sandbox. Each case first proves the
// ordinary, safe form still runs, so the refusal is about the escape and not an unrelated failure.

#include "regenerate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace cli = tessera::compiler::codegen::cli;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

[[nodiscard]] bool log_has(const cli::Outcome& outcome, std::string_view needle) {
    for (const cli::Message& message : outcome.messages) {
        if (message.text.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

struct Run {
    cli::Options options;

    [[nodiscard]] cli::Outcome operator()(const fs::path& input, const fs::path& out,
                                          const fs::path& root) const {
        cli::Options next = options;
        next.inputs.push_back(input.string());
        next.output_dir = out.string();
        next.root = root.string();
        next.module_name = "App";
        next.collect_generated = true;
        return cli::run(next);
    }
};

void test_a_stylesheet_cannot_escape_the_root() {
    const fs::path proj = fs::current_path() / "import-safety-scratch" / "escape";
    fs::create_directories(proj / "ui");
    // The secret sits above the project root the run is given, reachable only through `..`.
    write_file(proj.parent_path() / "secret.css", ".outside { color: red; }\n");
    write_file(proj / "ui" / "app.css", ".inside { color: blue; }\n");

    // Control: an in-tree import still loads and the run succeeds.
    write_file(proj / "ui" / "App.tsx", "import \"./app.css\";\n"
                                        "export function App() { return <View />; }\n");
    const Run run;
    const cli::Outcome normal = run(proj / "ui" / "App.tsx", proj / "out-normal", proj);
    check(normal.exit_code == 0, "an in-tree stylesheet import still builds");

    // The escape: `<proj>/ui/../../secret.css` leaves the root `<proj>`.
    write_file(proj / "ui" / "App.tsx", "import \"../../secret.css\";\n"
                                        "export function App() { return <View />; }\n");
    const cli::Outcome escaped = run(proj / "ui" / "App.tsx", proj / "out-escaped", proj);
    check(escaped.exit_code == 1, "a stylesheet import that leaves the root fails the run");
    check(log_has(escaped, "TESSERA_SEC_PATH_ESCAPE"),
          "the escaped stylesheet import is reported as a path escape");
    check(!fs::exists(proj / "out-escaped" / "App.g.hpp"),
          "an escaped import produces no generated output");
}

// One file of a chain: it imports the next component and uses it, so nothing is optimized away.
std::string chain_file(int index, int last) {
    if (index == last) {
        return "export function C" + std::to_string(index) + "() { return <View />; }\n";
    }
    const std::string next = std::to_string(index + 1);
    return "import { C" + next + " } from \"./N" + next +
           "\";\n"
           "export function C" +
           std::to_string(index) + "() { return <View><C" + next + " /></View>; }\n";
}

void test_a_deep_import_chain_is_reported_not_fatal() {
    const fs::path proj = fs::current_path() / "import-safety-scratch" / "chain";
    fs::create_directories(proj);

    // A short chain still builds: the budget is not a limit on ordinary graphs.
    write_file(proj / "App.tsx", "import { C1 } from \"./N1\";\n"
                                 "export function App() { return <View><C1 /></View>; }\n");
    write_file(proj / "N1.tsx", "export function C1() { return <View />; }\n");
    Run salted;
    salted.options.salt = "chain";
    const cli::Outcome normal = salted(proj / "App.tsx", proj / "out-normal", proj);
    check(normal.exit_code == 0, "a normal import graph still builds");

    // `kMaxImportChainDepth` is 256; 300 links crosses it. Before the fix the walk recursed all
    // 300 deep with no diagnostic (a much longer chain overflows the stack).
    constexpr int kLast = 300;
    write_file(proj / "App.tsx", chain_file(0, kLast));
    for (int index = 1; index <= kLast; ++index) {
        write_file(proj / ("N" + std::to_string(index) + ".tsx"), chain_file(index, kLast));
    }
    const cli::Outcome deep = salted(proj / "App.tsx", proj / "out-deep", proj);
    check(deep.exit_code == 1, "an import chain beyond the budget fails the run");
    check(log_has(deep, "TESSERA_CG_IMPORT_CHAIN_TOO_DEEP"),
          "the over-deep import chain is reported, not a crash");
}

} // namespace

int main() {
    std::error_code ignored;
    const fs::path work = fs::current_path() / "import-safety-scratch";
    fs::remove_all(work, ignored);

    test_a_stylesheet_cannot_escape_the_root();
    test_a_deep_import_chain_is_reported_not_fatal();

    fs::remove_all(work, ignored);
    if (failures != 0) {
        tessera::testing::err() << "codegen_import_safety: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "codegen_import_safety: ok\n";
    return 0;
}
