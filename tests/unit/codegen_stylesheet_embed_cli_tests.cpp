// SPDX-License-Identifier: MIT

// The CLI half of the embedded stylesheet tests (issue #81, ADR-048): the real `tessera_codegen`
// compiles a project's CSS into `<module>_stylesheets.hpp`, the emitted blob loads back through
// `load_stylesheet_blob`, a second run is a no-op, and a broken stylesheet fails the build. Split
// from `codegen_stylesheet_embed_tests.cpp` (which keeps the in-memory header shape) so each file
// stays under the source-size limit.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/stylesheet_blob.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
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
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::string quoted(const fs::path& path) {
    return "\"" + path.string() + "\"";
}

int run_cli(const fs::path& cli, const std::string& arguments, const fs::path& log_dir) {
    const fs::path log = log_dir / "cli.log";
#ifdef _WIN32
    // cmd strips a leading quote from the whole /c command, so invoke through `call`.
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

constexpr std::string_view kCss = ".card { color: #ff0000; padding: 4px 8px; }\n"
                                  "@media (min-width: 600px) { .card { padding: 16px; } }\n";

bool same_items(const std::vector<style::PreparedItem>& left,
                const std::vector<style::PreparedItem>& right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (left[i].kind != right[i].kind || left[i].media.size() != right[i].media.size() ||
            left[i].declarations.size() != right[i].declarations.size() ||
            left[i].layer != right[i].layer) {
            return false;
        }
        for (std::size_t d = 0; d < left[i].declarations.size(); ++d) {
            if (left[i].declarations[d].property != right[i].declarations[d].property ||
                left[i].declarations[d].value != right[i].declarations[d].value ||
                left[i].declarations[d].important != right[i].declarations[d].important) {
                return false;
            }
        }
    }
    return true;
}

// The array initializer bytes of `kStylesheetBlob_<id>`, decoded back from the hex text.
std::vector<std::uint8_t> blob_bytes(std::string_view header, std::string_view symbol) {
    std::vector<std::uint8_t> bytes;
    const std::string marker = " " + std::string(symbol) + " = {";
    const std::size_t begin = header.find(marker);
    if (begin == std::string_view::npos) {
        return bytes;
    }
    const std::size_t end = header.find("};", begin);
    if (end == std::string_view::npos) {
        return bytes;
    }
    const std::string_view block = header.substr(begin, end - begin);
    const auto digit = [](char c) -> int {
        if (c >= '0' && c <= '9') {
            return c - '0';
        }
        if (c >= 'a' && c <= 'f') {
            return c - 'a' + 10;
        }
        return -1;
    };
    for (std::size_t i = 0; i + 3 < block.size(); ++i) {
        if (block[i] != '0' || block[i + 1] != 'x') {
            continue;
        }
        const int high = digit(block[i + 2]);
        const int low = digit(block[i + 3]);
        if (high < 0 || low < 0) {
            continue;
        }
        bytes.push_back(static_cast<std::uint8_t>(high * 16 + low));
        i += 3;
    }
    return bytes;
}

// A project with one TSX screen importing `./app.css`; a salt (tessera.json) makes the paths
// project-relative, so the emitted table names `ui/app.css` deterministically.
struct TempProject {
    fs::path work;
    fs::path project;
    fs::path out;
    fs::path log_dir;

    explicit TempProject(bool make_output) {
        work = fs::temp_directory_path() / "tessera-codegen-stylesheet-embed";
        project = work / "project";
        out = work / "out";
        log_dir = work / "logs";
        std::error_code error;
        fs::remove_all(work, error);
        fs::create_directories(project / "ui");
        fs::create_directories(log_dir);
        if (make_output) {
            fs::create_directories(out);
        }
        write_file(project / "tessera.json",
                   R"({"schemaVersion":3,"app":{"namespace":"factory"}})");
        write_file(project / "ui" / "App.tsx",
                   "import \"./app.css\";\nfunction App() { return <View />; }\n");
    }

    void write_css(std::string_view text) const {
        write_file(project / "ui" / "app.css", text);
    }

    [[nodiscard]] std::string arguments(bool check_only) const {
        return std::string(check_only ? "--check" : "--write") + " --embed-blobs --out " +
               quoted(out) + " --namespace demo " + quoted(project / "ui" / "App.tsx");
    }
    // The default run (ADR-120): the constexpr tables only, no blob.
    [[nodiscard]] std::string table_arguments() const {
        return "--write --out " + quoted(out) + " --namespace demo " +
               quoted(project / "ui" / "App.tsx");
    }
};

void test_cli_embeds_and_loads(const fs::path& cli) {
    TempProject project(true);
    project.write_css(kCss);
    check(run_cli(cli, project.arguments(false), project.log_dir) == 0,
          "the embedding run exits 0");
    const std::string log = read_file(project.log_dir / "cli.log");
    check(log.find("TESSERA_CG_STYLESHEET_NOT_EMBEDDED") == std::string::npos,
          "an embedded sheet has no not-embedded warning");

    const fs::path header_path = project.out / "demo_stylesheets.hpp";
    check(fs::exists(header_path), "the run writes <module>_stylesheets.hpp");
    const std::string header = read_file(header_path);
    check(header.find("\"ui/app.css\"") != std::string::npos, "the table names the project path");
    check(header.find("kStylesheetBlob_css_ui_app") != std::string::npos,
          "the stylesheet id is sanitized into the array name");

    const std::vector<std::uint8_t> bytes = blob_bytes(header, "kStylesheetBlob_css_ui_app");
    const style::PreparedStyleSheet direct = style::prepare_stylesheet(kCss);
    const std::vector<std::uint8_t> serialized = style::serialize_stylesheet(direct);
    check(bytes == serialized, "the emitted bytes are exactly the serializer output");

    const auto loaded = style::load_stylesheet_blob(bytes);
    check(loaded.has_value(), "the emitted bytes load with load_stylesheet_blob");
    if (loaded) {
        check(loaded->source_hash == direct.source_hash, "the loaded source hash matches");
        check(loaded->layers == direct.layers, "the loaded layer table matches");
        check(same_items(loaded->items, direct.items),
              "the loaded items match a direct prepare of the same CSS");
    }

    // A second regeneration is a byte- and mtime-no-op, and --check accepts it.
    const auto mtime = fs::last_write_time(header_path);
    check(run_cli(cli, project.arguments(false), project.log_dir) == 0, "a second run exits 0");
    check(read_file(header_path) == header, "a second run is byte-identical");
    check(fs::last_write_time(header_path) == mtime, "a second run does not rewrite the header");
    check(run_cli(cli, project.arguments(true), project.log_dir) == 0,
          "--check accepts the embedded output");

    // A CSS edit changes the blob and is drift for --check.
    project.write_css(std::string(kCss) + ".card { color: blue; }\n");
    check(run_cli(cli, project.arguments(true), project.log_dir) == 1,
          "--check reports a stale embedded blob");
    check(run_cli(cli, project.arguments(false), project.log_dir) == 0,
          "the edited CSS regenerates");
    check(read_file(header_path) != header, "the edited CSS changes the embedded bytes");

    std::error_code error;
    fs::remove_all(project.work, error);
}

// ADR-120: without `--embed-blobs` the run writes the constexpr tables and no blob, and the tables
// name the selectors as build-time symbols.
void test_cli_default_embeds_tables(const fs::path& cli) {
    TempProject project(true);
    project.write_css(kCss);
    check(run_cli(cli, project.table_arguments(), project.log_dir) == 0, "the default run exits 0");
    check(!fs::exists(project.out / "demo_stylesheets.hpp"),
          "no blob header without --embed-blobs");
    const fs::path tables_path = project.out / "demo_style_tables.hpp";
    check(fs::exists(tables_path), "the run writes <module>_style_tables.hpp");
    const std::string tables = read_file(tables_path);
    check(tables.find("kStaticStylesheets") != std::string::npos &&
              tables.find("\"ui/app.css\"") != std::string::npos,
          "the registration table names the project path");
    check(tables.find("constexpr") != std::string::npos &&
              tables.find("kSheet_compounds") != std::string::npos,
          "the sheet is constexpr arrays");
    const auto mtime = fs::last_write_time(tables_path);
    check(run_cli(cli, project.table_arguments(), project.log_dir) == 0, "a second run exits 0");
    check(read_file(tables_path) == tables && fs::last_write_time(tables_path) == mtime,
          "a second run is a byte- and mtime-no-op");
    std::error_code error;
    fs::remove_all(project.work, error);
}

void test_cli_rejects_broken_css(const fs::path& cli) {
    TempProject project(false);
    project.write_css(".card { content: \"unterminated;\n}\n");
    check(run_cli(cli, project.arguments(false), project.log_dir) == 1,
          "a syntactically broken stylesheet exits 1");
    const std::string log = read_file(project.log_dir / "cli.log");
    check(log.find("app.css") != std::string::npos, "the diagnostic names the stylesheet");
    check(log.find("TESSERA_CSS_SYNTAX") != std::string::npos,
          "the diagnostic carries the CSS code");
    check(!fs::exists(project.out / "demo_stylesheets.hpp"),
          "a broken stylesheet produces no blob header");

    std::error_code error;
    fs::remove_all(project.work, error);
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_stylesheet_embed_cli_tests CLI\n";
        return 2;
    }
    const fs::path cli = fs::path(argv[1]).make_preferred();
    test_cli_embeds_and_loads(cli);
    test_cli_default_embeds_tables(cli);
    test_cli_rejects_broken_css(cli);
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen stylesheet embed CLI tests passed\n";
    return 0;
}

#else

int main() {
    tessera::testing::out() << "codegen stylesheet embed CLI tests skipped: subprocess execution "
                               "is unavailable on this platform\n";
    return 0;
}

#endif // TESSERA_EMBED_TESTS_NO_SUBPROCESS
