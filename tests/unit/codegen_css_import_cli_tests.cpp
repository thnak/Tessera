// SPDX-License-Identifier: MIT

// The CLI half of `@import` inlining (ADR-141 section 1, issue #1804): the real `tessera_codegen`
// resolves an `@import` relative to the importing file and through a package root, embeds the
// inlined result, and fails the build with a `TESSERA_CSS_IMPORT_*` code, located in the file the
// import sits in, for a missing file, a cycle, a path outside the project and a late import.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/stylesheet_blob.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#if !defined(_WIN32) && !defined(TESSERA_EMBED_TESTS_NO_SUBPROCESS)
#include <sys/wait.h>
#endif

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(TESSERA_NO_SUBPROCESS) ||                                                              \
    (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
#define TESSERA_EMBED_TESTS_NO_SUBPROCESS 1
#endif

#if !defined(TESSERA_EMBED_TESTS_NO_SUBPROCESS)

namespace {

namespace style = tessera::ui::style;
namespace fs = std::filesystem;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    return text.str();
}

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::string quoted(const fs::path& path) {
    return "\"" + path.string() + "\"";
}

int run_cli(const fs::path& cli, const std::string& arguments, const fs::path& log_dir) {
    const fs::path log = log_dir / "cli.log";
#ifdef _WIN32
    const std::string prefix = "call ";
#else
    const std::string prefix;
#endif
    const std::string command =
        prefix + quoted(cli) + " " + arguments + " > " + quoted(log) + " 2>&1";
    const int status = std::system(command.c_str());
#ifdef _WIN32
    return status;
#else
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

// The array initializer bytes of `kStylesheetBlob_<id>`, decoded back from the hex text.
std::vector<std::uint8_t> blob_bytes(std::string_view header, std::string_view symbol) {
    std::vector<std::uint8_t> bytes;
    const std::string marker = " " + std::string(symbol) + " = {";
    const std::size_t begin = header.find(marker);
    const std::size_t end = begin == std::string_view::npos ? begin : header.find("};", begin);
    if (end == std::string_view::npos) {
        return bytes;
    }
    const std::string_view block = header.substr(begin, end - begin);
    const auto digit = [](char c) -> int {
        if (c >= '0' && c <= '9') {
            return c - '0';
        }
        return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    };
    for (std::size_t i = 0; i + 3 < block.size(); ++i) {
        if (block[i] != '0' || block[i + 1] != 'x') {
            continue;
        }
        const int high = digit(block[i + 2]);
        const int low = digit(block[i + 3]);
        if (high >= 0 && low >= 0) {
            bytes.push_back(static_cast<std::uint8_t>((high * 16) + low));
            i += 3;
        }
    }
    return bytes;
}

// `work/project/ui/App.tsx` imports `./app.css`; a package `kit` lives in `packages/kit`.
struct TempProject {
    fs::path work;
    fs::path project;
    fs::path out;
    fs::path log_dir;

    TempProject() {
        work = fs::temp_directory_path() / "tessera-codegen-css-import";
        project = work / "project";
        out = work / "out";
        log_dir = work / "logs";
        std::error_code error;
        fs::remove_all(work, error);
        fs::create_directories(out);
        fs::create_directories(log_dir);
        write_file(project / "tessera.json",
                   R"({"schemaVersion":3,"app":{"namespace":"factory"},)"
                   R"("packages":[{"name":"kit","root":"packages/kit"}]})");
        write_file(project / "packages" / "kit" / "index.tsx",
                   "export function Kit() { return <View />; }\n");
        write_file(project / "ui" / "App.tsx",
                   "import \"./app.css\";\nfunction App() { return <View />; }\n");
    }

    ~TempProject() {
        std::error_code error;
        fs::remove_all(work, error);
    }

    [[nodiscard]] std::string arguments() const {
        return "--write --embed-blobs --out " + quoted(out) + " --namespace demo " +
               quoted(project / "ui" / "App.tsx");
    }

    [[nodiscard]] std::string log() const {
        return read_file(log_dir / "cli.log");
    }
};

void test_inlines_relative_and_package_imports(const fs::path& cli) {
    TempProject project;
    write_file(project.project / "ui" / "tokens.css", ".token { color: #112233; }\n");
    write_file(project.project / "packages" / "kit" / "theme.css", ".kit { margin: 2px; }\n");
    write_file(project.project / "ui" / "app.css",
               "@import \"./tokens.css\";\n@import \"kit/theme.css\" layer(kit);\n"
               ".card { padding: 4px; }\n");
    check(run_cli(cli, project.arguments(), project.log_dir) == 0, "an importing sheet builds");

    const std::string header = read_file(project.out / "demo_stylesheets.hpp");
    const std::vector<std::uint8_t> bytes = blob_bytes(header, "kStylesheetBlob_css_ui_app");
    const auto loaded = style::load_stylesheet_blob(bytes);
    check(loaded.has_value(), "the embedded blob loads");
    if (!loaded) {
        return;
    }
    const style::PreparedStyleSheet by_hand = style::prepare_stylesheet(
        ".token { color: #112233; }\n@layer kit { .kit { margin: 2px; } }\n"
        ".card { padding: 4px; }\n");
    bool same = loaded->items.size() == by_hand.items.size() && loaded->layers == by_hand.layers;
    for (std::size_t i = 0; same && i < by_hand.items.size(); ++i) {
        same = loaded->items[i].kind == by_hand.items[i].kind &&
               loaded->items[i].layer == by_hand.items[i].layer &&
               loaded->items[i].declarations.size() == by_hand.items[i].declarations.size();
    }
    check(same, "the blob is what the hand-inlined sheet prepares to");
}

void expect_failure(const fs::path& cli, TempProject& project, std::string_view css,
                    std::string_view code, std::string_view located, std::string_view message) {
    write_file(project.project / "ui" / "app.css", css);
    check(run_cli(cli, project.arguments(), project.log_dir) == 1,
          std::string(message) + ": exits 1");
    const std::string log = project.log();
    check(log.contains(code), std::string(message) + ": carries " + std::string(code));
    check(located.empty() || log.contains(located),
          std::string(message) + ": is located at " + std::string(located));
}

void test_refusals(const fs::path& cli) {
    {
        TempProject project;
        expect_failure(cli, project, ".a { color: red; }\n@import \"./nope.css\";\n",
                       "TESSERA_CSS_IMPORT_LATE", "ui/app.css:2:1", "a late import");
    }
    {
        TempProject project;
        expect_failure(cli, project, "@import \"./nope.css\";\n", "TESSERA_CSS_IMPORT_UNRESOLVED",
                       "ui/app.css:1:1", "a missing file");
    }
    {
        TempProject project;
        write_file(project.project / "ui" / "a.css", "@import \"./app.css\";\n");
        expect_failure(cli, project, "@import \"./a.css\";\n", "TESSERA_CSS_IMPORT_CYCLE",
                       "ui/a.css:1:1", "a cycle");
    }
    {
        TempProject project;
        write_file(project.work / "outside.css", ".x { color: red; }\n");
        expect_failure(cli, project, "@import \"../../outside.css\";\n",
                       "TESSERA_CSS_IMPORT_OUTSIDE_ROOT", "ui/app.css:1:1",
                       "a path outside the root");
    }
    {
        TempProject project;
        expect_failure(cli, project, "@import url(https://example.com/x.css);\n",
                       "TESSERA_CSS_IMPORT_UNRESOLVED", "ui/app.css:1:1", "a remote import");
    }
    {
        // The error is in the imported file, so it is located against that file's text.
        TempProject project;
        write_file(project.project / "ui" / "base.css", "\n\n@import \"./gone.css\";\n");
        expect_failure(cli, project, "@import \"./base.css\";\n", "TESSERA_CSS_IMPORT_UNRESOLVED",
                       "ui/base.css:3:1", "a nested missing file");
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_css_import_cli_tests CLI\n";
        return 2;
    }
    const fs::path cli = fs::path(argv[1]).make_preferred();
    test_inlines_relative_and_package_imports(cli);
    test_refusals(cli);
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen css import CLI tests passed\n";
    return 0;
}

#else

int main() {
    tessera::testing::out() << "codegen css import CLI tests skipped: subprocess execution is "
                               "unavailable on this platform\n";
    return 0;
}

#endif // TESSERA_EMBED_TESTS_NO_SUBPROCESS
