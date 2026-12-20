// SPDX-License-Identifier: MIT

// `--used-hooks` of tessera_codegen (issue #1559): a successful run writes the sorted built-in
// hook set the compiled module uses, including source shims and their canonical lowered hooks; a
// failed run writes nothing.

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
        tessera::testing::err() << "usage: codegen_cli_hooks_tests CLI WORK_DIR\n";
        return 2;
    }
    const fs::path cli = fs::path(argv[1]).make_preferred();
    const fs::path work = fs::path(argv[2]);
    std::error_code error;
    fs::remove_all(work, error);
    fs::create_directories(work);

    const fs::path app = work / "App.tsx";
    write_file(app, "export function App() {\n"
                    "  const [count, setCount] = useState(0);\n"
                    "  useTimeout(() => setCount(1), 100);\n"
                    "  return <View><Text>{count}</Text></View>;\n"
                    "}\n");
    const fs::path log = work / "cli.log";
    const fs::path out = work / "out";
    const fs::path report = work / "hooks.txt";
    const std::string generate = " --write --out \"" + out.string() + "\" --namespace demo";
    check(run_cli(cli,
                  generate + " --used-hooks \"" + report.string() + "\" \"" + app.string() + "\"",
                  log) == 0,
          "a run with hooks exits 0");
    check(read_file(report) == "useEffect\nuseState\nuseTimeout\n",
          "the report lists source shim and canonical hooks sorted");

    const fs::path check_report = work / "hooks-check.txt";
    check(run_cli(cli,
                  " --check --out \"" + out.string() + "\" --namespace demo --used-hooks \"" +
                      check_report.string() + "\" \"" + app.string() + "\"",
                  log) == 0,
          "--check with --used-hooks exits 0");
    check(read_file(check_report) == read_file(report), "--check writes the same hook report");

    const fs::path plain = work / "Plain.tsx";
    write_file(plain, "export function Plain() {\n  return <Text>Hello</Text>;\n}\n");
    const fs::path empty_report = work / "empty.txt";
    check(run_cli(cli,
                  " --write --out \"" + (work / "plain-out").string() +
                      "\" --namespace demo --used-hooks \"" + empty_report.string() + "\" \"" +
                      plain.string() + "\"",
                  log) == 0,
          "a hook-free app exits 0");
    check(fs::exists(empty_report) && read_file(empty_report).empty(),
          "a hook-free app writes an empty report");

    const fs::path broken = work / "Broken.tsx";
    write_file(broken, "export function Broken() {\n"
                       "  const x = useNotAHook();\n"
                       "  return <Text>{x}</Text>;\n"
                       "}\n");
    const fs::path broken_report = work / "broken.txt";
    check(run_cli(cli,
                  " --write --out \"" + (work / "broken-out").string() +
                      "\" --namespace demo --used-hooks \"" + broken_report.string() + "\" \"" +
                      broken.string() + "\"",
                  log) == 1,
          "a failed run exits 1");
    check(!fs::exists(broken_report), "a failed run writes no hook report");

    fs::remove_all(work, error);
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen cli hooks tests passed\n";
    return 0;
}
