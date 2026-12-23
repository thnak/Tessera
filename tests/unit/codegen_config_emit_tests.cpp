// SPDX-License-Identifier: MIT
//
// The generated `<module>_config.hpp` (issue #1898): `tessera.json` `config` becomes the schema an
// app hands to `appfw::Config`. Runs the real `cli::run()` in process over a tiny fixture
// project, like `codegen_locales_emit_tests`.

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
    const fs::path work = fs::current_path(ignored) / "config-emit-scratch";
    fs::remove_all(work, ignored);
    fs::create_directories(work);

    const std::string header =
        R"({"schemaVersion":3,"app":{"namespace":"factory"},"codegen":{"namespace":"factory::gen"})";

    {
        Fixture fixture{work / "basic", work / "basic", 0, {}};
        fixture.configure(header + R"(,"config":{"allowed":["api.host","api.port","API_TOKEN"],)"
                                   R"("values":{"api.host":"a\"b","api.port":8080}}})");
        const cli::Outcome outcome = fixture.run();
        check(outcome.exit_code == 0, "a valid config section exits 0");
        const cli::GeneratedEntry* file = generated(outcome, "App_config.hpp");
        check(file != nullptr, "the run generates App_config.hpp");
        if (file != nullptr) {
            const std::string& text = file->text;
            check(contains(text, "#include \"tessera/appfw/config.hpp\""), "includes the schema");
            check(contains(text, "namespace factory::gen {"), "uses codegen.namespace");
            check(contains(text, "\"API_TOKEN\","), "every declared key is listed");
            check(contains(text, "{\"api.host\", \"a\\\"b\"},"), "values are escaped literals");
            check(contains(text, "{\"api.port\", \"8080\"},"), "a number becomes text");
            check(read_file(fixture.last / "App_config.hpp") == text, "written to disk");
        }
    }
    {
        Fixture fixture{work / "none", work / "none", 0, {}};
        fixture.configure(header + "}");
        const cli::Outcome outcome = fixture.run();
        check(outcome.exit_code == 0 && generated(outcome, "App_config.hpp") == nullptr,
              "no config section, no file");
    }
    {
        Fixture fixture{work / "invalid", work / "invalid", 0, {}};
        const auto refused = [&](std::string_view config, std::string_view why) {
            fixture.configure(header + R"(,"config":)" + std::string(config) + "}");
            check(fixture.run().exit_code == 1, why);
        };
        refused("[]", "config must be an object");
        refused("{}", "allowed is required");
        refused(R"({"allowed":"a"})", "allowed must be an array");
        refused(R"({"allowed":["1a"]})", "a key name is checked");
        refused(R"({"allowed":["a","a"]})", "a duplicate key is rejected");
        refused(R"({"allowed":[],"other":1})", "an unknown member is rejected");
        refused(R"({"allowed":["a"],"values":{"b":"x"}})", "an undeclared value is rejected");
        refused(R"({"allowed":["a"],"values":{"a":[1]}})", "a non-scalar value is rejected");
    }

    {
        Fixture fixture{work / "net", work / "net", 0, {}};
        fixture.configure(header + R"(,"net":{"allowCleartext":true,)"
                                   R"("overrides":{"file":"dev/overrides.json"}}})");
        const cli::Outcome outcome = fixture.run();
        const cli::GeneratedEntry* file = generated(outcome, "App_net.hpp");
        check(file != nullptr, "the run generates App_net.hpp");
        if (file != nullptr) {
            const std::string& text = file->text;
            check(contains(text, "kAllowCleartext = true;"), "the cleartext policy");
            check(position_of(text, "#if defined(TESSERA_HOST_OVERRIDE)") <
                      position_of(text, "dev/overrides.json"),
                  "the override path is only in a build with the override");
        }
        for (const std::string_view bad :
             {R"({"overrides":{"file":"../x.json"}})", R"({"overrides":{"file":"/x.json"}})",
              R"({"overrides":{}})", R"({"allowCleartext":1})", R"({"other":1})"}) {
            fixture.configure(header + R"(,"net":)" + std::string(bad) + "}");
            check(fixture.run().exit_code == 1, "a bad net section is rejected");
        }
    }

    if (failures != 0) {
        tessera::testing::err() << "codegen_config_emit: " << failures << " failure(s)\n";
        return 1;
    }
    fs::remove_all(work, ignored);
    tessera::testing::out() << "codegen_config_emit: ok\n";
    return 0;
}
