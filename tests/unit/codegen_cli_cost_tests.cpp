// SPDX-License-Identifier: MIT

// `ui.cost` of tessera.json (issue #1392, project-config-v1.md): the limits of the cost warnings
// come from the project config. A record over a limit is a warning, so the run still exits 0 and
// writes its output; a raised limit or a limit of 0 silences it; a malformed value is a config
// error.

#include "tessera/testing/err_stream.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

#if !defined(_WIN32)
#include <sys/wait.h>
#endif

namespace {

namespace fs = std::filesystem;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

int run_cli(const fs::path& cli, const std::string& arguments, const fs::path& log) {
#ifdef _WIN32
    // cmd strips a leading quote from the whole /c command, so invoke through `call`.
    const std::string prefix = "call ";
#else
    const std::string prefix;
#endif
    const std::string command =
        prefix + "\"" + cli.string() + "\" " + arguments + " > \"" + log.string() + "\" 2>&1";
    const int status = std::system(command.c_str());
#ifdef _WIN32
    return status;
#else
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    return text.str();
}

void write_file(const fs::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        tessera::testing::err() << "usage: codegen_cli_cost_tests CLI WORK_DIR\n";
        return 2;
    }
    const fs::path cli = fs::path(argv[1]).make_preferred();
    const fs::path work = fs::path(argv[2]);
    std::error_code error;
    fs::remove_all(work, error);
    fs::create_directories(work);

    // Nine strings: 9 fields, 288 bytes, over the 256-byte default but far under 24 fields.
    write_file(work / "App.tsx",
               "type Heavy = { a: string; b: string; c: string; d: string; e: string; f: string; "
               "g: string; h: string; i: string; };\n"
               "export function App({ item }: { item: Heavy }) {\n"
               "  return <Text>{item.a}</Text>;\n}\n");
    const fs::path log = work / "cli.log";
    int run = 0;
    const auto run_with = [&](const std::string& cost) {
        write_file(work / "tessera.json",
                   R"({"schemaVersion":2,"app":{"namespace":"cost"},"ui":{"cost":)" + cost + "}}");
        return run_cli(cli,
                       "--write --out \"" + (work / ("out" + std::to_string(++run))).string() +
                           "\" --namespace demo \"" + (work / "App.tsx").string() + "\"",
                       log);
    };
    const auto warns = [&](std::string_view code) {
        return read_file(log).find(code) != std::string::npos;
    };

    check(run_with("{}") == 0, "the default limits: a warning-only run exits 0");
    check(warns("TESSERA_IR_LARGE_RECORD"), "the default limits report the large record");
    check(warns("TESSERA_IR_LARGE_PROP_BY_VALUE"), "and the prop that holds it by value");
    check(fs::exists(work / "out1" / "App.g.hpp"), "a warning-only run still writes its output");

    check(run_with(R"({"largeRecordBytes":512})") == 0, "a raised byte limit runs");
    check(!warns("TESSERA_IR_LARGE_RECORD"), "a raised byte limit silences the record warning");
    check(run_with(R"({"largeRecordBytes":64,"largeRecordFields":4})") == 0, "lowered limits run");
    check(warns("TESSERA_IR_LARGE_RECORD"), "lowered limits keep the record warning");
    check(run_with(R"({"largeRecordBytes":0,"largeRecordFields":0})") == 0, "both checks off runs");
    check(!warns("TESSERA_IR_LARGE_RECORD") && !warns("TESSERA_IR_LARGE_PROP_BY_VALUE"),
          "a limit of 0 turns the checks off");

    check(run_with(R"({"largeRecordBytes":-1})") == 1, "a negative limit is rejected");
    check(warns("ui.cost.largeRecordBytes"), "the error names the key");
    check(run_with(R"({"largeRecordBytes":"big"})") == 1, "a non-integer limit is rejected");
    check(run_with(R"({"largeProps":10})") == 1, "an unknown cost key is rejected");
    check(run_with("5") == 1, "ui.cost must be an object");

    fs::remove_all(work, error);
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen cli cost tests passed\n";
    return 0;
}
