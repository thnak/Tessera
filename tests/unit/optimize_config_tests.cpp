// SPDX-License-Identifier: MIT

// ADR-097 slice 0, the user-facing parts through the built CLI: `compiler.optimize` and
// `compiler.passes.<name>` of tessera.json, `--remarks[=PASS]` and `--dump-ir-after=PASS`. A
// malformed setting is a config error that names the key; remarks are silent unless asked for.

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
        tessera::testing::err() << "usage: optimize_config_tests CLI WORK_DIR\n";
        return 2;
    }
    const fs::path cli = fs::path(argv[1]).make_preferred();
    const fs::path work = fs::path(argv[2]);
    std::error_code error;
    fs::remove_all(work, error);
    fs::create_directories(work);

    // Two lists: one whose rows keep state (not windowed, and says so) and one that is.
    write_file(work / "App.tsx",
               "import { useState } from 'react';\n"
               "type Item = { id: string; label: string };\n"
               "function Counter({ label }: { label: string }) {\n"
               "  const [n, setN] = useState(0);\n"
               "  return <Text>{label}</Text>;\n"
               "}\n"
               "export function App({ items }: { items: Item[] }) {\n"
               "  return (\n"
               "    <View>\n"
               "      {items.map((item) => <Counter key={item.id} label={item.label} />)}\n"
               "    </View>\n"
               "  );\n"
               "}\n");
    const fs::path log = work / "cli.log";
    int run = 0;
    const auto run_with = [&](const std::string& compiler, const std::string& flags = {}) {
        write_file(work / "tessera.json",
                   R"({"schemaVersion":2,"app":{"namespace":"opt"})" +
                       (compiler.empty() ? std::string() : ",\"compiler\":" + compiler) + "}");
        return run_cli(cli,
                       "--write --out \"" + (work / ("out" + std::to_string(++run))).string() +
                           "\" --namespace demo " + flags + " \"" + (work / "App.tsx").string() +
                           "\"",
                       log);
    };
    const auto said = [&](std::string_view text) {
        return read_file(log).find(text) != std::string::npos;
    };

    check(run_with("") == 0, "no compiler object: the defaults run");
    check(said("TESSERA_WINDOWING_INELIGIBLE"), "the list with stateful rows warns, as before");
    check(!said("remark["), "remarks are silent by default");

    check(run_with("", "--remarks") == 0, "--remarks runs");
    check(said("remark[windowing] missed: this list is not windowed"),
          "--remarks says why the list was not windowed");
    check(run_with("", "--remarks=windowing") == 0 && said("remark[windowing]"),
          "--remarks=PASS names a pass");
    check(run_with("", "--remarks=nope") == 2 && said("not a pass"),
          "an unknown pass in --remarks is a usage error");
    check(run_with("", "--dump-ir-after=windowing") == 0 && said("\"components\""),
          "--dump-ir-after prints the IR JSON");
    check(run_with("", "--dump-ir-after=nope") == 2 && said("not a pass"),
          "an unknown pass in --dump-ir-after is a usage error");

    const fs::path document = work / "diagnostics.json";
    check(run_with("", "--remarks --diagnostics-json \"" + document.string() + "\"") == 0,
          "--diagnostics-json with --remarks runs");
    const std::string json = read_file(document);
    check(json.find("\"remark\"") != std::string::npos &&
              json.find("\"warning\"") != std::string::npos,
          "the document carries the remark as severity remark beside the warning");
    check(run_with("", "--diagnostics-json \"" + document.string() + "\"") == 0 &&
              read_file(document).find("\"remark\"") == std::string::npos,
          "and without --remarks it is unchanged");

    check(run_with(R"({"optimize":true})") == 0, "compiler.optimize true runs");
    check(run_with(R"({"optimize":false})") == 0, "compiler.optimize false runs");
    check(said("TESSERA_WINDOWING_INELIGIBLE"), "the warning does not depend on the switch");
    check(run_with(R"({"passes":{"windowing":"off"}})") == 0, "compiler.passes.windowing off runs");
    check(run_with(R"({"passes":{"windowing":"on"}})") == 0, "compiler.passes.windowing on runs");
    check(run_with(R"({"optimize":false,"passes":{"windowing":"on"}})", "--remarks") == 0 &&
              !said("applied"),
          "optimize false wins over a pass that is on");

    check(run_with(R"({"optimize":"yes"})") == 1 && said("compiler.optimize"),
          "a non-boolean optimize is rejected and named");
    check(run_with(R"({"passes":{"windowing":"maybe"}})") == 1 && said("compiler.passes.windowing"),
          "a pass setting other than on or off is rejected and named");
    check(run_with(R"({"passes":{"windowing":false}})") == 1, "a boolean pass setting is rejected");
    check(run_with(R"({"passes":{"nope":"off"}})") == 1 && said("compiler.passes.nope"),
          "an unknown pass is rejected and named");
    check(run_with(R"({"passes":[]})") == 1 && said("compiler.passes"), "passes must be an object");
    check(run_with(R"({"level":2})") == 1 && said("compiler.level"),
          "an unknown compiler key is rejected and named");
    check(run_with("5") == 1 && said("compiler"), "compiler must be an object");

    fs::remove_all(work, error);
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "optimize config tests passed\n";
    return 0;
}
