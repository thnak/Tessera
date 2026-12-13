// SPDX-License-Identifier: MIT
//
// Add-on manifests through the real driver (ADR-082 slice 1, docs/specs/add-on-manifest-v1.md): a
// valid add-on is accepted, and each rejected manifest stops the run with exit code 1 and its
// stable `TESSERA_PACKAGE_*` code. The parser has its own unit test (add_on_manifest_tests.cpp);
// this one covers the wiring: which packages are read, the file-existence check and the diagnostic
// form.

#include "tessera/testing/err_stream.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#ifndef _WIN32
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

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

[[nodiscard]] std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

[[nodiscard]] std::string shell_quote(std::string_view text) {
    return "\"" + std::string(text) + "\"";
}

// Runs the codegen CLI and returns its exit code, output captured to `log_dir/cli.log`.
int run_cli(const std::string& cli, const std::string& arguments, const fs::path& log_dir) {
    std::string command;
#ifdef _WIN32
    command = "call "; // cmd strips a leading quote from the whole command line
#endif
    command += shell_quote(cli) + ' ' + arguments + " > " +
               shell_quote((log_dir / "cli.log").generic_string()) + " 2>&1";
    const int status = std::system(command.c_str());
#ifdef _WIN32
    return status;
#else
    return status != -1 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        tessera::testing::err() << "usage: add_on_manifest_cli_tests <codegen-cli>\n";
        return 2;
    }
    const std::string cli = argv[1];

    std::error_code ignored;
    const fs::path work = fs::current_path(ignored) / "add-on-manifest-scratch";
    fs::remove_all(work, ignored);
    fs::create_directories(work / "logs");
    const fs::path log_dir = work / "logs";

    const fs::path project = work / "project";
    const fs::path package = project / "packages" / "acme";
    write_file(project / "ui" / "App.tsx", "function App() { return <View />; }\n");
    write_file(project / "tessera.json",
               R"({"schemaVersion":2,"app":{"namespace":"factory"},"permissions":["camera"],)"
               R"("packages":[{"name":"acme.charts","root":"packages/acme"}]})");
    write_file(package / "src" / "Chart.tsx", "function Chart() { return <View />; }\n");
    write_file(package / "style" / "charts.css", ".chart { color: red; }\n");
    write_file(package / "ui" / "services.json", R"({"version":1,"services":[]})");

    int count = 0;
    const auto run = [&] {
        const fs::path output = work / ("out-" + std::to_string(++count));
        return run_cli(cli,
                       "--write --out " + shell_quote(output.generic_string()) + " --root " +
                           shell_quote(project.generic_string()) + ' ' +
                           shell_quote((project / "ui" / "App.tsx").generic_string()),
                       log_dir);
    };
    const auto manifest = [&](std::string_view fields) {
        write_file(package / "tessera-package.json",
                   R"({"name":"acme.charts","version":"0.3.0")" + std::string(fields) + "}");
    };
    const auto log_has = [&](std::string_view text) {
        return read_file(log_dir / "cli.log").find(text) != std::string::npos;
    };

    check(run() == 0, "a project whose package has no manifest is unaffected");

    manifest("");
    check(run() == 0, "a plain name/version manifest is unaffected");

    manifest(R"(,"homepage":"x","requires":{"tessera":"^0.1.0"},)"
             R"("contributes":{"components":["src/"],"stylesheets":["style/charts.css"],)"
             R"("services":"ui/services.json"},"capabilities":["camera"])");
    check(run() == 0, "a valid add-on manifest is accepted");

    manifest(R"(,"contributes":{"services":"ui/services.json"},"capabilities":["storage"])");
    check(run() == 1 && log_has("TESSERA_PACKAGE_CAPABILITY_UNKNOWN") && log_has("storage"),
          "a capability outside the permissions vocabulary stops the run");

    manifest(R"(,"contributes":{"services":"ui/services.json"},"capabilities":["microphone"])");
    check(run() == 1 && log_has("TESSERA_ADDON_CAPABILITY_UNGRANTED") && log_has("service") &&
              log_has("not a sandbox"),
          "a capability the app did not accept stops the run, worded as an audit aid");

    manifest(R"(,"contributes":{"stylesheets":["style/charts.css"]},"capabilities":["camera"])");
    check(run() == 0 && log_has("TESSERA_ADDON_CAPABILITY_UNUSED"),
          "an accepted capability nothing could use is a warning only");

    manifest(R"(,"contributes":{"stylesheets":["style/missing.css"]})");
    check(run() == 1 && log_has("TESSERA_PACKAGE_CONTRIBUTION_MISSING") &&
              log_has("style/missing.css"),
          "a contribution that does not exist stops the run");

    manifest(R"(,"contributes":{"componets":["src/"]})");
    check(run() == 1 && log_has("TESSERA_PACKAGE_CONTRIBUTION_KIND"),
          "an unknown contribution kind stops the run");

    manifest(R"(,"contributes":{"assets":["../project/ui/"]})");
    check(run() == 1 && log_has("TESSERA_PACKAGE_PATH"),
          "a path escaping the package stops the run");

    manifest(R"(,"requires":{"tessera":"latest"})");
    check(run() == 1 && log_has("TESSERA_PACKAGE_REQUIRES"), "a malformed range stops the run");

    manifest(R"(,"requires":{"tessera":"^0.1.0","extensionApi":"^0.1.0"})");
    check(run() == 0, "ranges the compiler and Extension API satisfy are accepted");

    manifest(
        R"(,"requires":{"extensionApi":"^1.0.0"},"contributes":{"stylesheets":["style/x.css"]})");
    check(run() == 1 && log_has("TESSERA_PACKAGE_REQUIRES") && log_has("requires.extensionApi") &&
              !log_has("CONTRIBUTION_MISSING"),
          "an unmet Extension API range stops the run before the contribution paths");

    manifest(R"(,"requires":{"tessera":"^0.2.0"})");
    check(run() == 1 && log_has("TESSERA_PACKAGE_REQUIRES") && log_has("requires.tessera") &&
              log_has("packages/acme/tessera-package.json"),
          "an unmet compiler range stops the run and names the manifest");

    write_file(package / "tessera-package.json",
               R"({"name":"other","version":"0.3.0","contributes":{}})");
    check(run() == 1 && log_has("TESSERA_PACKAGE_MANIFEST"),
          "an add-on naming another package stops");

    if (failures != 0) {
        tessera::testing::err() << "add_on_manifest_cli: " << failures << " failure(s)\n";
        return 1;
    }
    fs::remove_all(work, ignored);
    tessera::testing::out() << "add_on_manifest_cli: ok\n";
    return 0;
}
