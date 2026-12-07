// SPDX-License-Identifier: MIT
//
// The default-locale catalog of a codegen run (issues #1105, #1108,
// docs/specs/store-i18n-shims-v1.md section 4.2): the file is found from `tessera.json`
// `i18n.catalogDir` and `i18n.defaultLocale` with no flag, `t("key")` is checked against it,
// `--catalog` overrides it, and a key no `t()` reads is reported (a warning, an error with
// `--strict-catalog`).

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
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
        std::cerr << "FAIL: " << message << "\n";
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
    if (!in) {
        return {};
    }
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Wrap a string in double quotes for a shell command line. Named `shell_quote`, not `quoted`:
// `std::quoted` is in <iomanip>/<utility>, unqualified lookup finds it through ADL for a
// `std::string` argument, and the resulting overload set resolves to `_Quote_out` instead of this
// function. Call sites pass `.generic_string()` for a path so nothing implicitly constructs an
// `fs::path`.
[[nodiscard]] std::string shell_quote(std::string_view text) {
    std::string result = "\"";
    result += text;
    result += '"';
    return result;
}

// Runs the codegen CLI over `input` and returns its exit code, with stdout/stderr captured to
// `log_dir/cli.log` so a diagnostic can be asserted.
int run_cli(const std::string& cli, const std::string& arguments, const fs::path& log_dir) {
    std::string command;
#ifdef _WIN32
    // `cmd` strips a leading quote from the whole command line, so a quoted executable path as the
    // first token loses its quotes and becomes "The filename, directory name, or volume label
    // syntax is incorrect". `call` puts a bare token first, exactly as `codegen_cli_tests` does.
    command = "call ";
#endif
    command += shell_quote(cli);
    command += ' ';
    command += arguments;
    command += " > ";
    command += shell_quote((log_dir / "cli.log").generic_string());
    command += " 2>&1";
    const int status = std::system(command.c_str());
#ifdef _WIN32
    return status;
#else
    // POSIX `system` returns a wait status, not an exit code: the code is in the high byte. Without
    // this the test reads a *rejected* run (exit 1 -> status 256) and a successful one (exit 0 ->
    // status 0) as the same, so every rejection case "passed" while asserting nothing - which is
    // the failure mode a cross-platform lane exists to find.
    if (status == -1) {
        return -1;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: codegen_catalog_cli_tests <codegen-cli>\n";
        return 2;
    }
    const std::string cli = argv[1];
    std::error_code ignored;
    const fs::path work = fs::current_path(ignored) / "catalog-cli-scratch";
    fs::remove_all(work, ignored);
    const fs::path log_dir = work / "logs";
    fs::create_directories(log_dir);
    const fs::path project = work / "project";
    const auto page = [&](std::string_view keys) {
        std::string body = "import { useTranslation } from \"react-i18next\";\n"
                           "export function App() {\n  const { t } = useTranslation();\n"
                           "  return <View>";
        for (const char* key : {"greeting", "title"}) {
            if (keys.find(key) != std::string_view::npos) {
                body += "<Text>{t(\"" + std::string(key) + "\")}</Text>";
            }
        }
        if (keys.find("typo") != std::string_view::npos) {
            body += "<Text>{t(\"titel\")}</Text>";
        }
        body += "</View>;\n}\n";
        write_file(project / "ui" / "App.tsx", body);
    };
    int counter = 0;
    const auto run = [&](std::string_view config_extra, std::string_view flags = {}) {
        write_file(project / "tessera.json",
                   std::string(R"({"schemaVersion":2,"app":{"namespace":"factory"})") +
                       std::string(config_extra) + "}");
        std::string arguments = "--write --out ";
        arguments += shell_quote((work / ("out-" + std::to_string(counter++))).generic_string());
        arguments += " --root ";
        arguments += shell_quote(project.generic_string());
        arguments += ' ';
        arguments += flags;
        arguments += ' ';
        arguments += shell_quote((project / "ui" / "App.tsx").generic_string());
        return run_cli(cli, arguments, log_dir);
    };
    const auto log_has = [&](std::string_view text) {
        return read_file(log_dir / "cli.log").find(text) != std::string::npos;
    };

    // No catalog file at the derived location: a key is only checked to be a literal.
    page("greeting typo");
    check(run("") == 0, "no catalog file, no key check");

    // The defaults: locales/en-US.json.
    write_file(project / "locales" / "en-US.json",
               R"({"greeting":"Hello","title":"Title","orphan":"Never read"})");
    page("greeting title");
    check(run("") == 0, "the default location is read, an unused key is only a warning");
    check(log_has("TESSERA_I18N_UNUSED_KEY") && log_has("catalog key `orphan`"),
          "the unused key is reported by name");
    check(!log_has("catalog key `title`") && !log_has("catalog key `greeting`"),
          "a key a t() reads is not reported");
    check(run("", "--strict-catalog") == 1 && log_has("error: TESSERA_I18N_UNUSED_KEY"),
          "--strict-catalog makes an unused key an error");
    page("greeting title typo");
    check(run("") == 1 && log_has("not in the default-locale catalog"),
          "a key outside the catalog is rejected with no flag");

    // tessera.json names the directory and the default locale.
    write_file(project / "i18n" / "de.json", R"({"greeting":"Hallo","title":"Titel","titel":"x"})");
    check(run(R"(,"i18n":{"catalogDir":"i18n","defaultLocale":"de"})") == 0,
          "i18n.catalogDir and i18n.defaultLocale locate the file");
    check(!log_has("not in the default-locale catalog"), "the typo is a key of that catalog");
    check(run(R"(,"i18n":{"defaultLocale":"de"})") == 0, "a missing de.json in locales is skipped");

    // --catalog overrides the derived file.
    write_file(work / "other.json", R"({"greeting":"A"})");
    check(run(R"(,"i18n":{"catalogDir":"i18n","defaultLocale":"de"})",
              "--catalog " + shell_quote((work / "other.json").generic_string())) == 1,
          "an explicit --catalog wins over the derived file");

    // Rejected configuration.
    check(run(R"(,"i18n":{"catalogDir":"../up"})") == 1 && log_has("i18n.catalogDir"),
          "an escaping catalogDir is rejected");
    check(run(R"(,"i18n":{"defaultLocale":"a/b"})") == 1 && log_has("i18n.defaultLocale"),
          "a path in defaultLocale is rejected");
    check(run(R"(,"i18n":[])") == 1, "a non-object i18n is rejected");

    // A malformed catalog file is a setup error, not a silent skip.
    write_file(project / "locales" / "en-US.json", "{not json");
    check(run("") == 2 && log_has("catalog"), "an unreadable catalog is an error");

    if (failures != 0) {
        std::cerr << "codegen_catalog_cli: " << failures << " failure(s)\n";
        return 1;
    }
    fs::remove_all(work, ignored);
    std::cout << "codegen_catalog_cli: ok\n";
    return 0;
}
