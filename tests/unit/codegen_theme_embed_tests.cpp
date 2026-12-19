// SPDX-License-Identifier: MIT

// Embedded theme asset (issue #81, ADR-048): the `<module>_theme.hpp` file codegen emits for a
// project whose tessera.json names `assets.theme`, its exact shape and determinism, and the CLI
// path that parses the asset, serializes the blob, and fails the run with the file name and the
// typed code on a broken asset. Deterministic: hand-built IR, literal bytes, and a temp project
// under the system temp dir.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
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

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace style = tessera::ui::style;
namespace fs = std::filesystem;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "codegen_theme_embed: " << message << "\n";
        ++failures;
    }
}

void check_eq(std::string_view actual, std::string_view expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "codegen_theme_embed: " << message
                                << "\n  expected: " << expected << "\n  actual:   " << actual
                                << "\n";
        ++failures;
    }
}

std::string first_error(const codegen::CodegenResult& result) {
    if (result) {
        return {};
    }
    return result.error().empty() ? std::string("<empty>") : result.error().front();
}

// The embed family has no components: a module is only its theme blob, so the emitted header is
// mode-independent and the two emit modes produce the same bytes. The canonical ADR-040 path is
// called explicitly here (issue #218 removes the legacy usage, #219 the enum).
codegen::CodegenResult generate_base(const ir::IrModule& module,
                                     std::span<const codegen::StylesheetEmbed> embeds = {},
                                     std::optional<codegen::EmbeddedTheme> theme = std::nullopt) {
    return codegen::generate(module, embeds, theme);
}

ir::IrModule make_module() {
    ir::IrModule module;
    module.name = "demo";
    return module;
}

const codegen::GeneratedFile* find_file(const std::vector<codegen::GeneratedFile>& files,
                                        std::string_view path) {
    for (const codegen::GeneratedFile& file : files) {
        if (file.path == path) {
            return &file;
        }
    }
    return nullptr;
}

// The array initializer bytes of `kThemeBlob`, decoded back from the hex text.
std::vector<std::uint8_t> blob_bytes(std::string_view header) {
    std::vector<std::uint8_t> bytes;
    const std::string marker = " kThemeBlob = {";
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

void test_theme_header_is_pinned() {
    const std::vector<std::uint8_t> bytes{0x00, 0x01, 0xfe, 0xff};
    const auto result = generate_base(make_module(), {}, codegen::EmbeddedTheme{bytes});
    check(result.has_value(), "a module with a theme generates: " + first_error(result));
    if (!result) {
        return;
    }
    check_eq(std::to_string(result->size()), "1", "one component-less module emits only the theme");
    const codegen::GeneratedFile* header = find_file(*result, "demo_theme.hpp");
    check(header != nullptr, "the extra file is <module>_theme.hpp");
    if (header == nullptr) {
        return;
    }
    const std::string expected =
        "// Generated by tessera_codegen. Do not edit.\n"
        "// Embedded theme asset blob (docs/specs/compiled-stylesheet-v1.md): load with\n"
        "// tessera::ui::style::load_theme_asset_blob at startup.\n"
        "#pragma once\n"
        "#include <array>\n"
        "#include <cstdint>\n"
        "#include <span>\n"
        "#include \"tessera/ui/style/theme/theme_asset.hpp\"\n"
        "namespace demo {\n"
        "  inline constexpr std::array<std::uint8_t, 4> kThemeBlob = {\n"
        "    0x00, 0x01, 0xfe, 0xff,\n"
        "  };\n"
        "  inline constexpr tessera::ui::style::EmbeddedTheme kEmbeddedTheme = "
        "{std::span<const std::uint8_t>(kThemeBlob)};\n"
        "} // namespace demo\n";
    check_eq(header->text, expected, "the emitted header is pinned byte-for-byte");
    check(blob_bytes(header->text) == bytes, "the array decodes back to the blob");

    // More than one 12-byte line wraps, and the bytes stay lowercase hex.
    std::vector<std::uint8_t> many;
    for (std::uint8_t value = 0; value < 14; ++value) {
        many.push_back(value);
    }
    const auto wrapped = generate_base(make_module(), {}, codegen::EmbeddedTheme{many});
    check(wrapped.has_value(), "a longer blob generates");
    if (wrapped) {
        const codegen::GeneratedFile* wrapped_header = find_file(*wrapped, "demo_theme.hpp");
        check(wrapped_header != nullptr, "the theme header is emitted");
        if (wrapped_header != nullptr) {
            check(wrapped_header->text.find("    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, "
                                            "0x08, 0x09, 0x0a, 0x0b,\n") != std::string::npos,
                  "twelve bytes per line");
            check(wrapped_header->text.find("    0x0c, 0x0d,\n") != std::string::npos,
                  "the leftover bytes form the last line");
            check(wrapped_header->text.find("std::array<std::uint8_t, 14> kThemeBlob") !=
                      std::string::npos,
                  "the array size is the blob size");
            check(blob_bytes(wrapped_header->text) == many, "the wrapped array decodes");
        }
    }
}

void test_no_theme_no_file() {
    const auto result = generate_base(make_module());
    check(result.has_value() && result->empty(),
          "no theme means no extra file (and no component files here)");
    const auto warnings = codegen::codegen_warnings(make_module());
    check(warnings.empty(), "a module without stylesheets or theme has no warning");
}

void test_determinism_and_order() {
    const std::vector<std::uint8_t> bytes{1, 2, 3, 4, 5};
    const auto first = generate_base(make_module(), {}, codegen::EmbeddedTheme{bytes});
    const auto second = generate_base(make_module(), {}, codegen::EmbeddedTheme{bytes});
    check(first.has_value() && second.has_value(), "the module generates twice");
    if (!first || !second) {
        return;
    }
    check_eq(std::to_string(first->size()), std::to_string(second->size()), "same file count");
    for (std::size_t i = 0; i < first->size() && i < second->size(); ++i) {
        check_eq((*first)[i].path, (*second)[i].path, "same file path");
        check_eq((*first)[i].text, (*second)[i].text, "same file bytes");
    }

    // With stylesheet blobs too, the theme file is exactly one more file and comes after them.
    ir::IrModule module = make_module();
    module.stylesheets = {ir::StylesheetRef{"css::ui/app", "ui/app.css", "fnv1a64:0", {}}};
    const std::vector<codegen::StylesheetEmbed> embeds{{"ui/app.css", {0xaa, 0xbb}}};
    const auto both = generate_base(module, embeds, codegen::EmbeddedTheme{bytes});
    check(both.has_value(), "a module with a sheet and a theme generates");
    if (both) {
        check_eq(std::to_string(both->size()), "2", "one stylesheet file plus one theme file");
        check(find_file(*both, "demo_stylesheets.hpp") != nullptr,
              "the stylesheet file is present");
        check(find_file(*both, "demo_theme.hpp") != nullptr, "the theme file is present");
        if (!both->empty()) {
            check_eq(both->back().path, "demo_theme.hpp", "the theme file is appended last");
        }
    }
}

#if !defined(TESSERA_EMBED_TESTS_NO_SUBPROCESS)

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

constexpr std::string_view kThemeJson = R"({
  "schemaVersion": 1,
  "start": "light",
  "themes": {
    "light": { "--color-bg": "#ffffff", "--color-fg": "#111111" },
    "dark":  { "--color-bg": "#101014", "--color-fg": "#f2f2f2" }
  }
})";

struct TempProject {
    fs::path work;
    fs::path project;
    fs::path out;
    fs::path log_dir;

    explicit TempProject(bool make_output) {
        work = fs::temp_directory_path() / "tessera-codegen-theme-embed";
        project = work / "project";
        out = work / "out";
        log_dir = work / "logs";
        std::error_code error;
        fs::remove_all(work, error);
        fs::create_directories(project / "ui");
        fs::create_directories(project / "assets");
        fs::create_directories(log_dir);
        if (make_output) {
            fs::create_directories(out);
        }
        write_file(
            project / "tessera.json",
            R"({"schemaVersion":3,"app":{"namespace":"factory"},"assets":{"theme":"assets/theme.json"}})");
        write_file(project / "assets" / "theme.json", kThemeJson);
        write_file(project / "ui" / "App.tsx", "function App() { return <View />; }\n");
    }

    void write_theme(std::string_view text) const {
        write_file(project / "assets" / "theme.json", text);
    }

    [[nodiscard]] std::string arguments(bool check_only) const {
        return std::string(check_only ? "--check" : "--write") + " --out " + quoted(out) +
               " --namespace demo " + quoted(project / "ui" / "App.tsx");
    }
};

void test_cli_embeds_and_loads(const fs::path& cli) {
    TempProject project(true);
    check(run_cli(cli, project.arguments(false), project.log_dir) == 0,
          "the theme embedding run exits 0");
    const fs::path header_path = project.out / "demo_theme.hpp";
    check(fs::exists(header_path), "the run writes <module>_theme.hpp");
    const std::string header = read_file(header_path);
    check(header.find("#include \"tessera/ui/style/theme/theme_asset.hpp\"") != std::string::npos,
          "the header includes the engine theme header");
    check(header.find("tessera::ui::style::EmbeddedTheme kEmbeddedTheme") != std::string::npos,
          "the header defines kEmbeddedTheme");

    const std::vector<std::uint8_t> bytes = blob_bytes(header);
    const auto direct = style::parse_theme_asset(kThemeJson);
    check(direct.has_value(), "the fixture asset parses directly");
    if (direct) {
        check(bytes == style::serialize_theme_asset(*direct),
              "the emitted bytes are exactly the serializer output");
        const auto loaded = style::load_theme_asset_blob(bytes);
        check(loaded.has_value(), "the emitted bytes load with load_theme_asset_blob");
        if (loaded) {
            check(*loaded == *direct, "the loaded asset equals a direct parse");
        }
    }

    // A second run is a byte- and mtime-no-op, and --check accepts it.
    const auto mtime = fs::last_write_time(header_path);
    check(run_cli(cli, project.arguments(false), project.log_dir) == 0, "a second run exits 0");
    check(read_file(header_path) == header, "a second run is byte-identical");
    check(fs::last_write_time(header_path) == mtime, "a second run does not rewrite the header");
    check(run_cli(cli, project.arguments(true), project.log_dir) == 0,
          "--check accepts the embedded theme");

    // A theme edit changes the blob and is drift for --check.
    std::string edited(kThemeJson);
    const std::size_t color = edited.find("#ffffff");
    check(color != std::string::npos, "the fixture carries the token under test");
    if (color != std::string::npos) {
        edited.replace(color, 7, "#ff0000");
        project.write_theme(edited);
        check(run_cli(cli, project.arguments(true), project.log_dir) == 1,
              "--check reports a stale embedded theme blob");
        check(run_cli(cli, project.arguments(false), project.log_dir) == 0,
              "the edited theme regenerates");
        check(read_file(header_path) != header, "the edited theme changes the embedded bytes");
    }

    std::error_code error;
    fs::remove_all(project.work, error);
}

void test_cli_rejects_broken_theme(const fs::path& cli) {
    {
        TempProject project(false);
        project.write_theme("{\"schemaVersion\": 1,");
        check(run_cli(cli, project.arguments(false), project.log_dir) == 1,
              "invalid theme JSON exits 1");
        const std::string log = read_file(project.log_dir / "cli.log");
        check(log.find("theme.json") != std::string::npos, "the diagnostic names the asset file");
        check(log.find("TESSERA_THEME_VERSION") != std::string::npos,
              "the diagnostic carries the typed code");
        check(!fs::exists(project.out / "demo_theme.hpp"),
              "a broken asset produces no theme header");
        std::error_code error;
        fs::remove_all(project.work, error);
    }
    {
        TempProject project(false);
        project.write_theme(
            R"({"schemaVersion": 1, "start": "midnight", "themes": {"light": {}}})");
        check(run_cli(cli, project.arguments(false), project.log_dir) == 1,
              "an unknown start exits 1");
        const std::string log = read_file(project.log_dir / "cli.log");
        check(log.find("theme.json") != std::string::npos, "the diagnostic names the asset file");
        check(log.find("TESSERA_THEME_START_UNKNOWN") != std::string::npos,
              "the unknown start keeps its typed code");
        std::error_code error;
        fs::remove_all(project.work, error);
    }
    {
        TempProject project(false);
        project.write_theme(R"({"schemaVersion": 1, "themes": {"light": {"color-bg": "#fff"}}})");
        check(run_cli(cli, project.arguments(false), project.log_dir) == 1,
              "a malformed token exits 1");
        const std::string log = read_file(project.log_dir / "cli.log");
        check(log.find("TESSERA_THEME_VERSION") != std::string::npos,
              "the token shape error carries the schema code");
        std::error_code error;
        fs::remove_all(project.work, error);
    }
}

// A project without `assets.theme` emits no theme file and no theme warning (the pre-existing
// stylesheet path must be unchanged).
void test_cli_without_theme(const fs::path& cli) {
    TempProject project(true);
    write_file(project.project / "tessera.json",
               R"({"schemaVersion":3,"app":{"namespace":"factory"}})");
    check(run_cli(cli, project.arguments(false), project.log_dir) == 0,
          "a project without a theme still regenerates");
    check(!fs::exists(project.out / "demo_theme.hpp"), "no assets.theme means no theme file");
    const std::string log = read_file(project.log_dir / "cli.log");
    check(log.find("TESSERA_THEME") == std::string::npos, "no theme warning is reported");
    std::error_code error;
    fs::remove_all(project.work, error);
}

// `assets.themePins` (ADR-047 item 4): a satisfied pin embeds, an unsatisfied or malformed pin is a
// build error with a typed code, and no theme header is written for the failed run.
void test_cli_theme_pins(const fs::path& cli) {
    const std::string versioned = R"({"schemaVersion":1,"themeVersions":{"light":"1.2.0"},)"
                                  R"("themes":{"light":{"--bg":"#ffffff"}}})";
    const auto config = [](std::string_view pins) {
        return std::string(R"({"schemaVersion":3,"app":{"namespace":"factory"},)") +
               R"("assets":{"theme":"assets/theme.json","themePins":)" + std::string(pins) + "}}";
    };
    {
        TempProject project(true);
        project.write_theme(versioned);
        write_file(project.project / "tessera.json", config(R"({"light":"1"})"));
        check(run_cli(cli, project.arguments(false), project.log_dir) == 0,
              "a satisfied theme pin regenerates");
        check(fs::exists(project.out / "demo_theme.hpp"), "a satisfied pin still embeds the theme");
        std::error_code error;
        fs::remove_all(project.work, error);
    }
    {
        TempProject project(false);
        project.write_theme(versioned);
        write_file(project.project / "tessera.json", config(R"({"light":"2"})"));
        check(run_cli(cli, project.arguments(false), project.log_dir) == 1,
              "an unsatisfied theme pin exits 1");
        const std::string log = read_file(project.log_dir / "cli.log");
        check(log.find("TESSERA_THEME_VERSION_PIN") != std::string::npos,
              "the pin failure carries its typed code");
        check(log.find("1.2.0") != std::string::npos, "the diagnostic names the theme version");
        check(!fs::exists(project.out / "demo_theme.hpp"), "a failed pin produces no theme header");
        std::error_code error;
        fs::remove_all(project.work, error);
    }
    {
        TempProject project(false);
        write_file(project.project / "tessera.json", config(R"({"light":"^1"})"));
        check(run_cli(cli, project.arguments(false), project.log_dir) == 1,
              "a malformed theme pin exits 1");
        std::error_code error;
        fs::remove_all(project.work, error);
    }
}

#endif // TESSERA_EMBED_TESTS_NO_SUBPROCESS

} // namespace

int main(int argc, char** argv) {
#if !defined(TESSERA_EMBED_TESTS_NO_SUBPROCESS)
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_theme_embed_tests CLI\n";
        return 2;
    }
#else
    (void)argc;
    (void)argv;
#endif
    test_theme_header_is_pinned();
    test_no_theme_no_file();
    test_determinism_and_order();
#if !defined(TESSERA_EMBED_TESTS_NO_SUBPROCESS)
    test_cli_embeds_and_loads(fs::path(argv[1]).make_preferred());
    test_cli_rejects_broken_theme(fs::path(argv[1]).make_preferred());
    test_cli_without_theme(fs::path(argv[1]).make_preferred());
    test_cli_theme_pins(fs::path(argv[1]).make_preferred());
#else
    tessera::testing::out()
        << "codegen theme embed CLI tests skipped: subprocess execution is unavailable on "
           "this platform\n";
#endif
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen theme embed: ok\n";
    return 0;
}
