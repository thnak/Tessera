// SPDX-License-Identifier: MIT

// The codegen CLI must not fail a build on a warning. #1299 decision 2 drops a `<source type>` it
// cannot decode with `TESSERA_JSX_PICTURE_SOURCE`, a warning; a warning-only run exits 0 and still
// writes its output. (The `<picture>` rewrite's own cases live in jsx_svg; this is the CLI
// exit-code contract, which the expansion-sink path used to break by treating every diagnostic as
// an error.)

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

int run_cli(const fs::path& cli, const std::string& arguments, const fs::path& log) {
#ifdef _WIN32
    // cmd strips a leading quote from the whole /c command, so invoke through `call`; the exit
    // status of a called program is the program's own.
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

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_cli_warning_tests CLI\n";
        return 2;
    }
    const fs::path cli = fs::path(argv[1]).make_preferred();
    const fs::path work = fs::temp_directory_path() / "tessera-codegen-cli-warning-test";
    std::error_code error;
    fs::remove_all(work, error);
    fs::create_directories(work);

    // A `<picture>` source the build cannot decode is dropped with a warning; the `<img>` remains.
    const fs::path input = work / "W.tsx";
    {
        std::ofstream out(input, std::ios::binary | std::ios::trunc);
        out << "export function W() {\n"
               "  return <View><picture><source srcSet=\"a.avif\" type=\"image/avif\" />"
               "<img src=\"a.png\" alt=\"\" /></picture></View>;\n"
               "}\n";
    }
    const fs::path log = work / "cli.log";
    const int status = run_cli(
        cli, "--write --out \"" + (work / "out").string() + "\" \"" + input.string() + "\"", log);
    bool failed = false;
    if (status != 0) {
        tessera::testing::err() << "FAIL: a warning-only run exits 0 (got " << status << ")\n";
        failed = true;
    }
    if (read_file(log).find("TESSERA_JSX_PICTURE_SOURCE") == std::string::npos) {
        tessera::testing::err() << "FAIL: the dropped source is reported as a warning\n";
        failed = true;
    }
    if (!fs::exists(work / "out" / "W.g.hpp")) {
        tessera::testing::err() << "FAIL: a warning-only run still writes its output\n";
        failed = true;
    }

    fs::remove_all(work, error);
    if (failed) {
        return 1;
    }
    tessera::testing::out() << "codegen cli warning tests passed\n";
    return 0;
}
