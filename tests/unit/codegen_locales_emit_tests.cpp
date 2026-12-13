// SPDX-License-Identifier: MIT
//
// The generated `<module>_locales.hpp` (issue #1234): `tessera.json` `i18n` becomes a
// `SupportedLocale` array (tag + direction), the default and the fallback locale, so an app's
// composition root builds a `LocaleTable` from generated data instead of hand-keeping `kLocales`.
//
// Runs the real `cli::run()` in process (no subprocess, no %TEMP%), like
// `codegen_diagnostics_json_tests`, over a tiny fixture project. Covers: one entry per locale in
// document order, the RTL direction rule, the fallback/default constants, invalid config
// rejection, and the no-`i18n` case (no file, same output set as before).

#include "regenerate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace cli = tessera::compiler::codegen::cli;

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
    if (!in) {
        return {};
    }
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    return text.str();
}

[[nodiscard]] bool contains(std::string_view text, std::string_view needle) {
    return text.find(needle) != std::string_view::npos;
}

// The index of `needle` in `text`, or npos: used to assert document order.
[[nodiscard]] std::size_t position_of(std::string_view text, std::string_view needle) {
    return text.find(needle);
}

// One fixture project: `ui/App.tsx` plus the `tessera.json` written by `configure`. `run` writes
// into a fresh `out-<n>` and returns the CLI outcome; `last` is that directory, so a test can
// assert what reached the disk as well as what `outcome.generated` reported.
struct Fixture {
    fs::path project;
    fs::path work;
    int counter = 0;
    fs::path last;

    [[nodiscard]] cli::Outcome run() {
        cli::Options options;
        options.inputs.push_back((project / "ui" / "App.tsx").string());
        last = work / ("out-" + std::to_string(counter++));
        options.output_dir = last.string();
        options.root = project.string();
        // The module name the generated file is named after; `--namespace` sets it on the CLI.
        options.module_name = "App";
        options.collect_generated = true;
        return cli::run(options);
    }

    void configure(std::string_view config) {
        write_file(project / "ui" / "App.tsx", "function App() { return <View />; }\n");
        write_file(project / "tessera.json", config);
    }
};

// The generated file named `name` in `outcome`, or nullptr.
[[nodiscard]] const cli::GeneratedEntry* generated(const cli::Outcome& outcome,
                                                   std::string_view name) {
    for (const cli::GeneratedEntry& entry : outcome.generated) {
        if (entry.path == name) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace

int main() {
    std::error_code ignored;
    const fs::path work = fs::current_path(ignored) / "locales-emit-scratch";
    fs::remove_all(work, ignored);
    fs::create_directories(work);

    const std::string header =
        R"({"schemaVersion":1,"app":{"namespace":"factory"},"codegen":{"namespace":"factory::gen"})";

    // 1. One entry per locale, in order; an RTL tag is right-to-left; the default and fallback
    //    constants are emitted.
    {
        Fixture fixture{work / "basic", work / "basic", 0, {}};
        fixture.configure(header + R"(,"i18n":{"defaultLocale":"en","locales":["en","vi","ar"],)"
                                   R"("fallbackLocale":"en"}})");
        const cli::Outcome outcome = fixture.run();
        check(outcome.exit_code == 0, "a valid i18n config exits 0");
        const cli::GeneratedEntry* file = generated(outcome, "App_locales.hpp");
        check(file != nullptr, "the run generates App_locales.hpp");
        if (file != nullptr) {
            const std::string& text = file->text;
            check(contains(text, "#include \"tessera/appfw/i18n_locale.hpp\""),
                  "the header includes the SupportedLocale definition");
            check(contains(text, "namespace factory::gen {"), "the header uses codegen.namespace");
            check(contains(text, "inline constexpr std::string_view kDefaultLocale = \"en\";"),
                  "the default locale is emitted");
            check(contains(text, "inline constexpr std::string_view kFallbackLocale = \"en\";"),
                  "the fallback locale is emitted");
            check(contains(text, "{\"en\", ::tessera::appfw::TextDirection::LeftToRight},"),
                  "en is left-to-right");
            check(contains(text, "{\"vi\", ::tessera::appfw::TextDirection::LeftToRight},"),
                  "vi is left-to-right");
            check(contains(text, "{\"ar\", ::tessera::appfw::TextDirection::RightToLeft},"),
                  "ar is right-to-left");
            check(position_of(text, "\"en\"") < position_of(text, "\"vi\"") &&
                      position_of(text, "\"vi\"") < position_of(text, "\"ar\""),
                  "entries keep i18n.locales document order");
            // The file on disk matches the reported text (written only when changed).
            check(read_file(fixture.last / "App_locales.hpp") == text,
                  "the reported text is the file on disk");
        }
    }

    // 2. `locales` absent: the table is just the default locale, and fallbackLocale defaults to it.
    {
        Fixture fixture{work / "default-only", work / "default-only", 0, {}};
        fixture.configure(header + R"(,"i18n":{"defaultLocale":"he"}})");
        const cli::Outcome outcome = fixture.run();
        check(outcome.exit_code == 0, "an i18n object without locales exits 0");
        const cli::GeneratedEntry* file = generated(outcome, "App_locales.hpp");
        check(file != nullptr, "the default-only config still generates the header");
        if (file != nullptr) {
            check(contains(file->text, "{\"he\", ::tessera::appfw::TextDirection::RightToLeft},"),
                  "the sole locale is the default, and he is right-to-left");
            check(contains(file->text, "kFallbackLocale = \"he\";"),
                  "fallbackLocale defaults to defaultLocale");
        }
    }

    // 3. No `i18n` object at all: no locales file, and no empty file either.
    {
        Fixture fixture{work / "no-i18n", work / "no-i18n", 0, {}};
        fixture.configure(R"({"schemaVersion":1,"app":{"namespace":"factory"}})");
        const cli::Outcome outcome = fixture.run();
        check(outcome.exit_code == 0, "a project without i18n exits 0");
        check(generated(outcome, "App_locales.hpp") == nullptr,
              "a project without i18n generates no locales header");
        check(!fs::exists(fixture.last / "App_locales.hpp"), "no locales file is written to disk");
    }

    // 4. Invalid configuration is rejected with a setup error, not a bad table.
    {
        Fixture fixture{work / "invalid", work / "invalid", 0, {}};
        fixture.configure(header + R"(,"i18n":{"locales":["en",""]}})");
        check(fixture.run().exit_code == 1, "an empty locale tag is rejected");

        fixture.configure(header + R"(,"i18n":{"locales":["en-US","en_us"]}})");
        check(fixture.run().exit_code == 1, "a duplicate after folding is rejected");

        fixture.configure(header + R"(,"i18n":{"locales":"en"}})");
        check(fixture.run().exit_code == 1, "a non-array locales is rejected");

        fixture.configure(header + R"(,"i18n":{"locales":["en"],"fallbackLocale":"x/y"}})");
        check(fixture.run().exit_code == 1, "a malformed fallbackLocale is rejected");

        fixture.configure(header + R"(,"i18n":{"defaultLocale":"fr","locales":["en","vi"]}})");
        check(fixture.run().exit_code == 1, "a defaultLocale outside locales is rejected");

        fixture.configure(
            header + R"(,"i18n":{"defaultLocale":"en","locales":["en"],"fallbackLocale":"fr"}})");
        check(fixture.run().exit_code == 1, "a fallbackLocale outside locales is rejected");
    }

    if (failures != 0) {
        tessera::testing::err() << "codegen_locales_emit: " << failures << " failure(s)\n";
        return 1;
    }
    fs::remove_all(work, ignored);
    tessera::testing::out() << "codegen_locales_emit: ok\n";
    return 0;
}
