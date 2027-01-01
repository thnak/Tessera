// SPDX-License-Identifier: MIT
//
// `tessera new --template settings` (issue #1062): the scaffolded project compiles through the
// codegen CLI. The test scaffolds the template, stages the bundled library the way the generated
// CMakeLists.txt does (copy of packages/tessera-ui into the project), and runs the same
// `tessera_codegen --write --root <project> ui/App.tsx` command the build runs. A nonzero exit
// means an import that does not resolve, a library component the front end rejects, or a template
// that drifted from the library API. The scratch directory is under the build tree (never %TEMP%).
//
// Arguments: <work dir> <codegen cli> <library dir (packages)>.

#include "new_project.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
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

// Runs a command line; on Windows cmd.exe needs the whole line wrapped in one more pair of quotes.
int run_command(const std::string& line) {
#ifdef _WIN32
    return std::system(("\"" + line + "\"").c_str());
#else
    return std::system(line.c_str());
#endif
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        tessera::testing::err()
            << "usage: new_project_compile_tests <work> <codegen-cli> <packages-dir>\n";
        return 2;
    }
    const fs::path work = fs::absolute(argv[1]);
    const fs::path cli = fs::absolute(argv[2]);
    const fs::path packages = fs::absolute(argv[3]);
    std::error_code error;
    fs::remove_all(work, error);
    fs::create_directories(work, error);
    const fs::path project = work / "settings-app";

    const std::vector<std::string> args{project.string(), "--template", "settings"};
    std::vector<std::string_view> views(args.begin(), args.end());
    tessera::harness::StringSink out;
    tessera::harness::StringSink err;
    check(tessera::generator::run_new(views, out, err) == 0, "settings scaffolded: " + err.str());

    fs::create_directories(project / "packages", error);
    fs::copy(packages / "tessera-ui", project / "packages" / "tessera-ui",
             fs::copy_options::recursive, error);
    check(!error, "the library is staged: " + error.message());

    const fs::path generated = project / "generated";
    // The list the generated CMakeLists.txt writes from APP_STYLESHEETS (issue #1942).
    const fs::path sheets = work / "stylesheets.txt";
    std::ofstream(sheets) << "packages/tessera-ui/button.css\n"
                             "packages/tessera-ui/switch.css\n"
                             "packages/tessera-ui/radio.css\n"
                             "packages/tessera-ui/divider.css\n"
                             "packages/tessera-ui/layout.css\n"
                             "ui/app.css\n";
    const std::string line = "\"" + cli.string() + "\" --write --out \"" + generated.string() +
                             "\" --namespace settings_app --stylesheets \"" + sheets.string() +
                             "\" --root \"" + project.string() + "\" \"" +
                             (project / "ui" / "App.tsx").string() + "\"";
    check(run_command(line) == 0, "tessera_codegen accepts the settings project");
    check(fs::exists(generated / "App.g.hpp"), "App.g.hpp is generated");
    check(fs::exists(generated / "settings_app_style_tables.hpp"),
          "the style tables are generated");
    check(fs::exists(generated / "elements.g.hpp") && fs::exists(generated / "elements.g.cpp") &&
              fs::exists(generated / "elements.d.ts"),
          "the empty ui/elements.json still generates elements.g.hpp/.cpp and elements.d.ts");
    for (const char* name :
         {"Heading", "Divider", "Spacer", "Stack", "Switch", "RadioGroup", "Radio", "Button"}) {
        check(fs::exists(generated / (std::string(name) + ".g.hpp")),
              std::string(name) + ".g.hpp is generated for the library import");
        check(fs::exists(generated / (std::string(name) + ".cpp")),
              std::string(name) + ".cpp is scaffolded (the CMake source list names it)");
    }

    if (failures != 0) {
        tessera::testing::err() << "new_project_compile: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "new_project_compile: ok\n";
    return 0;
}
