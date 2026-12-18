// SPDX-License-Identifier: MIT

// Untrusted `tessera.json` and project-file handling in the codegen tools (docs/design/security.md
// section 2): the identifiers and paths that reach generated C++ are validated at the boundary, and
// a symbolic link that leaves the project root is refused instead of followed.
//
//   #1476  `codegen.namespace` is `ident(::ident)*`; `i18n.defaultLocale`/`fallbackLocale` are
//          locale tags (so they cannot inject a declaration or a path component).
//   #1504  `ui.limits.*` has a ceiling, so a project cannot disable the parser's stack guard.
//   #1475  a project source, stylesheet or element that resolves through a symlink out of the root
//          is refused with `TESSERA_SEC_PATH_ESCAPE`.
//
// Runs the real `cli::run()` in process, like `codegen_locales_emit_tests`, over a tiny fixture
// project, so no subprocess and no %TEMP% write is needed.

#include "regenerate.hpp"
#include "regenerate_images.hpp"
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

[[nodiscard]] bool contains(std::string_view text, std::string_view needle) {
    return text.find(needle) != std::string_view::npos;
}

constexpr std::string_view kApp = "export function App() { return <View />; }\n";

// The whole log of a run, so a test can assert the diagnostic it expects.
[[nodiscard]] std::string messages_of(const cli::Outcome& outcome) {
    std::string text;
    for (const cli::Message& message : outcome.messages) {
        text += message.text;
        text += '\n';
    }
    return text;
}

struct Fixture {
    fs::path project;
    fs::path work;
    int counter = 0;
    fs::path last;

    [[nodiscard]] cli::Outcome run(std::string_view entry = "ui/App.tsx") {
        cli::Options options;
        options.inputs.push_back((project / fs::path(entry)).string());
        last = work / ("out-" + std::to_string(counter++));
        options.output_dir = last.string();
        options.root = project.string();
        options.module_name = "App";
        options.collect_generated = true;
        return cli::run(options);
    }

    void configure(std::string_view config, std::string_view entry = "ui/App.tsx") {
        write_file(project / fs::path(entry), kApp);
        write_file(project / "tessera.json", config);
    }
};

// #1476 / #1504: a tessera.json field the run reads is validated, with a clean rejection (exit 1)
// and a diagnostic naming the field.
void rejects(std::string_view config, std::string_view needle, std::string_view what) {
    std::error_code ignored;
    const fs::path work = fs::current_path(ignored) / "project-hardening-scratch";
    // A fresh directory per case: the run refuses a config before it reads an input, so a stale
    // `App.tsx` from an earlier case must not decide the outcome.
    static int counter = 0;
    const fs::path dir = work / ("reject-" + std::to_string(counter++));
    fs::remove_all(dir, ignored);
    Fixture fixture{dir, dir, 0, {}};
    fixture.configure(config);
    const cli::Outcome outcome = fixture.run();
    check(outcome.exit_code == 1, std::string(what) + " exits 1");
    const std::string messages = messages_of(outcome);
    check(contains(messages, needle),
          std::string(what) + " names `" + std::string(needle) + "`: " + messages);
}

void accepts(std::string_view config, std::string_view what) {
    std::error_code ignored;
    const fs::path work = fs::current_path(ignored) / "project-hardening-scratch";
    static int counter = 0;
    const fs::path dir = work / ("accept-" + std::to_string(counter++));
    fs::remove_all(dir, ignored);
    Fixture fixture{dir, dir, 0, {}};
    fixture.configure(config);
    const cli::Outcome outcome = fixture.run();
    check(outcome.exit_code == 0, std::string(what) + " exits 0: " + messages_of(outcome));
}

void test_codegen_namespace() {
    constexpr std::string_view kHeader = R"({"schemaVersion":3,"app":{"namespace":"factory"})";
    // A namespace fragment cannot inject a declaration or close the namespace block.
    rejects(std::string(kHeader) + R"(,"codegen":{"namespace":"factory::gen} int x; //"}})",
            "codegen.namespace", "a codegen.namespace with an injected statement");
    rejects(std::string(kHeader) + R"(,"codegen":{"namespace":"a::b::"}})", "codegen.namespace",
            "a codegen.namespace with a trailing `::`");
    rejects(std::string(kHeader) + R"(,"codegen":{"namespace":"a b"}})", "codegen.namespace",
            "a codegen.namespace with a space");
    rejects(std::string(kHeader) + R"(,"codegen":{"namespace":""}})", "codegen.namespace",
            "an empty codegen.namespace");
    accepts(std::string(kHeader) + R"(,"codegen":{"namespace":"factory::gen"}})",
            "a qualified codegen.namespace");
    accepts(std::string(kHeader) + R"(,"codegen":{"namespace":"::a::b"}})",
            "a leading-:: codegen.namespace");
}

void test_locale_tags() {
    constexpr std::string_view kHeader = R"({"schemaVersion":3,"app":{"namespace":"factory"})";
    // The default and fallback tags are pseudolocales in generated C++ and file names: a quote or
    // a separator must be rejected as a locale tag, exactly as `locales[]` entries are. Without a
    // `locales` array the default becomes the sole locale, so the injected value reaches the
    // generated header unless the tag itself is validated.
    rejects(std::string(kHeader) + R"(,"i18n":{"defaultLocale":"en\" ; int x;"}})",
            "must be a non-empty locale tag", "a defaultLocale with an injected statement");
    rejects(std::string(kHeader) + R"(,"i18n":{"defaultLocale":"../etc"}})",
            "must be a non-empty locale tag", "a defaultLocale with `..`");
    rejects(
        std::string(kHeader) +
            R"(,"i18n":{"defaultLocale":"en","locales":["en"],"fallbackLocale":"en\" ; int x;"}})",
        "must be a non-empty locale tag", "a fallbackLocale with an injected statement");
    // A valid tag still generates, and the emitted literal is quoted normally.
    accepts(std::string(kHeader) + R"(,"i18n":{"defaultLocale":"en-US","locales":["en-US","ar"]}})",
            "a valid defaultLocale");
}

// #1359: `app.targets` is a subset of `windows`/`linux`, the same ids as the image
// decode-capability table; a typo must fail the run instead of silently leaving the project with an
// unknown target.
void test_targets() {
    constexpr std::string_view kHeader = R"({"schemaVersion":3,"app":{"namespace":"factory",)";
    rejects(std::string(kHeader) + R"("targets":["macos"]}})", "`app.targets` entry `macos`",
            "an unsupported app.targets entry");
    rejects(std::string(kHeader) + R"("targets":[]}})", "at least one target",
            "an empty app.targets array");
    rejects(std::string(kHeader) + R"("targets":"linux"}})", "must be an array",
            "a non-array app.targets");
    accepts(std::string(kHeader) + R"("targets":["windows","linux"]}})",
            "a valid app.targets array");
}

void test_limit_ceiling() {
    constexpr std::string_view kHeader = R"({"schemaVersion":3,"app":{"namespace":"factory"})";
    // #1504: a nesting depth that would recurse past the stack is refused at read time.
    rejects(std::string(kHeader) + R"(,"ui":{"limits":{"maxNestingDepth":100000000}}})",
            "maxNestingDepth", "an unbounded maxNestingDepth");
    rejects(std::string(kHeader) + R"(,"ui":{"limits":{"maxTokens":100000000}}})", "maxTokens",
            "an unbounded maxTokens");
    rejects(std::string(kHeader) + R"(,"ui":{"limits":{"maxFileBytes":900000000}}})",
            "maxFileBytes", "an unbounded maxFileBytes");
    // A raised but bounded limit still runs, and a legal deep file does not crash the build.
    std::error_code ignored;
    const fs::path work = fs::current_path(ignored) / "project-hardening-scratch";
    Fixture fixture{work / "deep", work / "deep", 0, {}};
    fixture.configure(std::string(kHeader) + R"(,"ui":{"limits":{"maxNestingDepth":4096}}})");
    // A moderately nested JSX expression (well under the raised limit) must compile, not crash.
    write_file(fixture.project / "ui" / "App.tsx",
               "export function App() {\n"
               "  return (\n"
               "    <View><View><View><View><View /></View></View></View></View>\n"
               "  );\n"
               "}\n");
    const cli::Outcome outcome = fixture.run();
    check(outcome.exit_code == 0,
          "a bounded maxNestingDepth accepts a deep-but-legal file: " + messages_of(outcome));
}

// Issue #1559: `ui.hooks.allowed` turns a known hook the project did not allow into
// `TESSERA_REACT_HOOK_NOT_ALLOWED`: an error under `strict` (default), a warning when false, and
// absent `ui.hooks` leaves the project unrestricted. A malformed block is a config error.
void test_hook_allowlist() {
    constexpr std::string_view kHeader = R"({"schemaVersion":3,"app":{"namespace":"factory"})";
    rejects(std::string(kHeader) + R"(,"ui":{"hooks":5}})", "`ui.hooks` must be an object",
            "a non-object ui.hooks");
    rejects(std::string(kHeader) + R"(,"ui":{"hooks":{"allowed":"useState"}}})",
            "must be an array of hook names", "a non-array ui.hooks.allowed");
    rejects(std::string(kHeader) + R"(,"ui":{"hooks":{"allowed":[""]}}})",
            "must be a non-empty string", "an empty ui.hooks.allowed entry");
    rejects(std::string(kHeader) + R"(,"ui":{"hooks":{"strict":true}}})",
            "`ui.hooks.allowed` is required", "ui.hooks with no allowed list");
    rejects(std::string(kHeader) + R"(,"ui":{"hooks":{"allowed":[],"other":1}}})",
            "`ui.hooks.other` is not a hook setting", "an unknown ui.hooks key");
    rejects(std::string(kHeader) + R"(,"ui":{"hooks":{"allowed":[],"strict":"yes"}}})",
            "`ui.hooks.strict` must be true or false", "a non-boolean ui.hooks.strict");
    accepts(std::string(kHeader) + R"(,"ui":{"hooks":{"allowed":[]}}})",
            "a config with no hooks block");

    std::error_code ignored;
    const fs::path work = fs::current_path(ignored) / "project-hardening-scratch";
    const auto run_with = [&](std::string_view hooks) {
        static int counter = 0;
        const fs::path dir = work / ("hooks-" + std::to_string(counter++));
        fs::remove_all(dir, ignored);
        Fixture fixture{dir, dir, 0, {}};
        fixture.configure(std::string(kHeader) + R"(,"ui":{"hooks":)" + std::string(hooks) + "}}");
        write_file(fixture.project / "ui" / "App.tsx", "export function App() {\n"
                                                       "  const [n, setN] = useState<int>(0);\n"
                                                       "  return <View/>;\n"
                                                       "}\n");
        return fixture.run();
    };
    const cli::Outcome denied = run_with(R"({"allowed":["useEffect"]})");
    check(denied.exit_code == 1, "strict (default) rejects a hook outside ui.hooks.allowed");
    const std::string denied_log = messages_of(denied);
    check(contains(denied_log, "TESSERA_REACT_HOOK_NOT_ALLOWED"),
          "the diagnostic code is TESSERA_REACT_HOOK_NOT_ALLOWED: " + denied_log);
    check(contains(denied_log, "useState"), "the diagnostic names the hook: " + denied_log);
    const cli::Outcome warned = run_with(R"({"allowed":["useEffect"],"strict":false})");
    check(warned.exit_code == 0, "strict false keeps the run succeeding: " + messages_of(warned));
    check(contains(messages_of(warned), "TESSERA_REACT_HOOK_NOT_ALLOWED"),
          "strict false still reports the warning");
    const cli::Outcome allowed = run_with(R"({"allowed":["useState"]})");
    check(allowed.exit_code == 0 &&
              !contains(messages_of(allowed), "TESSERA_REACT_HOOK_NOT_ALLOWED"),
          "an allowed hook reports no HOOK_NOT_ALLOWED: " + messages_of(allowed));

    // Package sources are library code compiled into the app; the project allowlist governs the
    // app's own files, so importing a component whose implementation uses a hook outside the list
    // must still compile (#1843).
    {
        const fs::path dir = work / "hooks-package";
        fs::remove_all(dir, ignored);
        Fixture fixture{dir, dir, 0, {}};
        fixture.configure(std::string(kHeader) +
                          R"(,"packages":[{"name":"lib","root":"packages/lib"}],)"
                          R"("ui":{"hooks":{"allowed":["useState"],"strict":true}}})");
        write_file(fixture.project / "ui" / "App.tsx",
                   "import { Widget } from \"lib/Widget\";\n"
                   "export function App() { return <Widget />; }\n");
        write_file(fixture.project / "packages" / "lib" / "Widget.tsx",
                   "export function Widget() {\n"
                   "  const [n, setN] = useState<int>(0);\n"
                   "  return <View />;\n"
                   "}\n");
        const cli::Outcome outcome = fixture.run();
        check(outcome.exit_code == 0 &&
                  !contains(messages_of(outcome), "TESSERA_REACT_HOOK_NOT_ALLOWED"),
              "a package source is exempt from the project hook allowlist: " +
                  messages_of(outcome));
    }
}

// #1477: the image header copies each asset name into a C++ literal, so a name with a quote or a
// control byte is escaped and cannot break the header; the check in the collector is the other
// half of the rule.
void test_image_name_is_escaped() {
    using tessera::compiler::codegen::cli::internal::emit_project_images_header;
    using tessera::compiler::codegen::cli::internal::ImageAsset;
    const std::vector<ImageAsset> images = {
        ImageAsset{"assets/a\"b\nc.png", "image/png", {0x00, 0x01}}};
    const std::string header = emit_project_images_header("imgapp", images);
    check(contains(header, "\"assets/a\\\"b\\nc.png\""),
          "an asset name with a quote and a newline is escaped");
    check(!contains(header, "assets/a\"b"), "no raw quote reaches the generated literal");
}

#ifndef _WIN32
void test_symlink_escape() {
    std::error_code ignored;
    const fs::path work = fs::current_path(ignored) / "project-hardening-scratch";
    const fs::path project = work / "symlink";
    fs::remove_all(project, ignored);
    fs::create_directories(project / "ui");
    const fs::path outside = work / "outside";
    fs::create_directories(outside);
    write_file(outside / "Secret.tsx", "export function Secret() { return <View />; }\n");
    write_file(project / "tessera.json", R"({"schemaVersion":3,"app":{"namespace":"factory"}})");

    // A symlinked input is refused before it is read.
    fs::create_symlink(outside / "Secret.tsx", project / "ui" / "App.tsx", ignored);
    if (fs::is_symlink(project / "ui" / "App.tsx")) {
        Fixture fixture{project, work / "symlink-out", 0, {}};
        const cli::Outcome outcome = fixture.run();
        check(outcome.exit_code != 0, "a symlinked input exits non-zero");
        check(contains(messages_of(outcome), "outside the project root") ||
                  contains(messages_of(outcome), "TESSERA_SEC_PATH_ESCAPE"),
              "a symlinked input is reported as outside the project root: " + messages_of(outcome));
    }

    // A symlinked import is refused too: the project root is the only tree a build reads.
    fs::remove(project / "ui" / "App.tsx", ignored);
    write_file(project / "ui" / "App.tsx", "import { Secret } from \"./Secret\";\n"
                                           "export function App() { return <View />; }\n");
    fs::create_symlink(outside / "Secret.tsx", project / "ui" / "Secret.tsx", ignored);
    if (fs::is_symlink(project / "ui" / "Secret.tsx")) {
        Fixture fixture{project, work / "symlink-import", 0, {}};
        const cli::Outcome outcome = fixture.run();
        check(outcome.exit_code != 0, "a symlinked import exits non-zero");
        check(contains(messages_of(outcome), "outside the project root") ||
                  contains(messages_of(outcome), "TESSERA_SEC_PATH_ESCAPE"),
              "a symlinked import is reported as outside the project root: " +
                  messages_of(outcome));
    }
}
#endif

} // namespace

int main() {
    std::error_code ignored;
    fs::remove_all(fs::current_path(ignored) / "project-hardening-scratch", ignored);

    test_codegen_namespace();
    test_locale_tags();
    test_targets();
    test_limit_ceiling();
    test_hook_allowlist();
    test_image_name_is_escaped();
#ifndef _WIN32
    test_symlink_escape();
#endif

    fs::remove_all(fs::current_path(ignored) / "project-hardening-scratch", ignored);
    if (failures != 0) {
        tessera::testing::err() << "project_hardening: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "project_hardening: ok\n";
    return 0;
}
