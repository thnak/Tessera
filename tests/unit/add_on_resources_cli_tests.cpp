// SPDX-License-Identifier: MIT
//
// Add-on stylesheets, assets, shaders and native paths merged through the real driver (ADR-082
// slice 4, docs/specs/add-on-manifest-v1.md): a fixture add-on carrying a stylesheet, an asset, a
// shader and native sources is merged with a second add-on, the generated headers list the sheets
// in package order and the shader ids with their SPIR-V includes, and each clash or bad
// contribution stops the run with a stable code naming the packages.

#include "tessera/testing/err_stream.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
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

[[nodiscard]] bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

[[nodiscard]] std::string quote(std::string_view text) {
    return "\"" + std::string(text) + "\"";
}

int run_cli(const std::string& cli, const std::string& arguments, const fs::path& log) {
    std::string command;
#ifdef _WIN32
    command = "call "; // cmd strips a leading quote from the whole command line
#endif
    command += quote(cli) + ' ' + arguments + " > " + quote(log.generic_string()) + " 2>&1";
    const int status = std::system(command.c_str());
#ifdef _WIN32
    return status;
#else
    return status != -1 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

constexpr std::string_view kApp = "import { useState } from \"tessera\";\n"
                                  "export function App() {\n"
                                  "  const [count, setCount] = useState<int>(0);\n"
                                  "  return <View onClick={() => setCount(count + 1)} />;\n"
                                  "}\n";

constexpr std::string_view kVert = "#version 450\nvoid main() { gl_Position = vec4(0.0); }\n";
constexpr std::string_view kFrag =
    "#version 450\nlayout(location = 0) out vec4 color;\nvoid main() { color = vec4(1.0); }\n";

[[nodiscard]] std::string shader_manifest(std::string_view id) {
    return R"({"manifestVersion":1,"shaders":[{"name":")" + std::string(id) +
           R"(","stages":["vertex","fragment"],)"
           R"("sources":{"vulkan":["glow.vert","glow.frag"]},)"
           R"("vertexLayout":[{"location":0,"format":"float2","semantic":"position"}],)"
           R"("tests":[{"name":"glow_smoke"}]}]})";
}

// The WebGPU twin (ADR-049): one WGSL module with the manifest's entry-point names.
constexpr std::string_view kWgsl =
    "@vertex fn vs_main() -> @builtin(position) vec4<f32> { return vec4<f32>(0.0); }\n"
    "@fragment fn fs_main() -> @location(0) vec4<f32> { return vec4<f32>(1.0); }\n";

[[nodiscard]] std::string shader_manifest_wgsl(std::string_view id) {
    return R"({"manifestVersion":1,"shaders":[{"name":")" + std::string(id) +
           R"(","stages":["vertex","fragment"],)"
           R"("entry":{"vertex":"vs_main","fragment":"fs_main"},)"
           R"("sources":{"vulkan":["glow.vert","glow.frag"],"webgpu":["glow.wgsl"]},)"
           R"("vertexLayout":[{"location":0,"format":"float2","semantic":"position"}],)"
           R"("tests":[{"name":"glow_smoke"}]}]})";
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        tessera::testing::err() << "usage: add_on_resources_cli_tests <codegen-cli>\n";
        return 2;
    }
    const std::string cli = argv[1];
    std::error_code ignored;
    const fs::path work = fs::current_path(ignored) / "add-on-resources-scratch";
    fs::remove_all(work, ignored);
    fs::create_directories(work);
    const fs::path project = work / "project";
    const fs::path log = work / "cli.log";

    write_file(project / "ui" / "App.tsx", kApp);
    write_file(project / "tessera.json",
               R"({"schemaVersion":3,"app":{"namespace":"factory"},"packages":[)"
               R"({"name":"acme.glow","root":"packages/glow"},)"
               R"({"name":"acme.other","root":"packages/other"}]})");
    const fs::path glow = project / "packages" / "glow";
    const fs::path other = project / "packages" / "other";
    write_file(glow / "tessera-package.json",
               R"({"name":"acme.glow","version":"1.0.0","contributes":{)"
               R"("stylesheets":["style/glow.css"],"assets":["icons/"],)"
               R"("shaders":"shaders/manifest.json"},)"
               R"("native":{"sources":["native/*.cpp"],"include":["native/include"]}})");
    write_file(glow / "style" / "glow.css", "@layer glow { .glow { color: red; } }\n");
    write_file(glow / "icons" / "a.svg", "<svg/>");
    write_file(glow / "icons" / "nested" / "n.svg", "<svg/>");
    write_file(glow / "native" / "glow.cpp", "int glow() { return 1; }\n");
    write_file(glow / "native" / "include" / "acme" / "glow.hpp", "#pragma once\n");
    write_file(glow / "shaders" / "manifest.json", shader_manifest("acme.glow"));
    write_file(glow / "shaders" / "glow.vert", kVert);
    write_file(glow / "shaders" / "glow.frag", kFrag);
    write_file(other / "tessera-package.json",
               R"({"name":"acme.other","version":"1.0.0","contributes":{)"
               R"("stylesheets":["style/other.css"],"assets":["icons/b.svg"]}})");
    write_file(other / "style" / "other.css", ".other { color: blue; }\n");
    write_file(other / "icons" / "b.svg", "<svg/>");

    int count = 0;
    fs::path output;
    // The application's own embed manifest, when the case under test exercises the
    // application-vs-add-on name check. Empty leaves the flag off, as a build with no app manifest.
    std::string asset_manifest_arg;
    const auto run = [&] {
        output = work / ("out-" + std::to_string(++count));
        return run_cli(cli,
                       "--write --out " + quote(output.generic_string()) + " --root " +
                           quote(project.generic_string()) + ' ' + asset_manifest_arg + ' ' +
                           quote((project / "ui" / "App.tsx").generic_string()),
                       log);
    };
    const auto log_has = [&](std::string_view text) { return has(read_file(log), text); };

    check(run() == 0, "an add-on with a stylesheet, assets, a shader and native paths merges: " +
                          read_file(log));
    std::string styles;
    std::string shaders;
    for (const fs::directory_entry& entry : fs::directory_iterator(output)) {
        const std::string name = entry.path().filename().string();
        if (name.ends_with("_add_on_stylesheets.hpp")) {
            styles = read_file(entry.path());
        } else if (name.ends_with("_add_on_shaders.hpp")) {
            shaders = read_file(entry.path());
        }
    }
    check(!styles.empty() && has(styles, "kEmbeddedStylesheets") &&
              has(styles, "packages/glow/style/glow.css") &&
              has(styles, "packages/other/style/other.css") &&
              styles.find("packages/glow/style/glow.css") <
                  styles.find("packages/other/style/other.css"),
          "the add-on stylesheet table lists the sheets in packages order");
    check(has(shaders, "kShaderId_acme_glow = \"acme.glow\"") &&
              has(shaders, "add_on_shaders/acme.glow/glow.vert.spv.inc") &&
              has(shaders, "add_on_shaders/acme.glow/glow.frag.spv.inc") &&
              has(shaders, "kShaderModules"),
          "the shader header registers the id and includes the glslc output of each source");
    const std::string first_styles = styles;
    check(run() == 0, "the merge runs again");
    std::string again;
    for (const fs::directory_entry& entry : fs::directory_iterator(output)) {
        if (entry.path().filename().string().ends_with("_add_on_stylesheets.hpp")) {
            again = read_file(entry.path());
        }
    }
    check(again == first_styles, "the add-on stylesheet header is deterministic");

    // A project without add-on resources writes none of the add-on headers.
    {
        const fs::path plain = work / "plain";
        write_file(plain / "ui" / "App.tsx", kApp);
        write_file(plain / "tessera.json", R"({"schemaVersion":3,"app":{"namespace":"factory"}})");
        const fs::path out = work / "plain-out";
        check(run_cli(cli,
                      "--write --out " + quote(out.generic_string()) + " --root " +
                          quote(plain.generic_string()) + ' ' +
                          quote((plain / "ui" / "App.tsx").generic_string()),
                      log) == 0,
              "a project without add-ons generates");
        bool any = false;
        for (const fs::directory_entry& entry : fs::directory_iterator(out)) {
            any = any || entry.path().filename().string().find("_add_on_") != std::string::npos;
        }
        check(!any, "no add-on header without add-on resources");
    }

    // Stylesheets.
    write_file(other / "style" / "other.css", "@layer tessera-ui.base { .x { color: red; } }\n");
    check(run() == 1 && log_has("TESSERA_PACKAGE_RESERVED_LAYER") && log_has("acme.other") &&
              log_has("packages/other/style/other.css:1:"),
          "an add-on may not write into the first-party tessera-ui layer");
    write_file(other / "style" / "other.css", ".x { content: \"open\n}\n");
    check(run() == 1 && log_has("TESSERA_CSS_SYNTAX") && log_has("packages/other/style/other.css"),
          "an add-on stylesheet with a lexical error fails the build");
    write_file(other / "style" / "other.css", ".other { color: blue; }\n");

    // Assets.
    write_file(other / "icons" / "b.svg", "<svg/>");
    write_file(other / "tessera-package.json",
               R"({"name":"acme.other","version":"1.0.0","contributes":{)"
               R"("assets":["icons/"]}})");
    write_file(other / "icons" / "A.svg", "<svg/>");
    check(run() == 1 && log_has("TESSERA_PACKAGE_COLLISION") && log_has("package `acme.other`") &&
              log_has("package `acme.glow`") && log_has("icons/A.svg"),
          "two add-ons contributing one asset name (case-insensitively) collide");
    fs::remove(other / "icons" / "A.svg");
    write_file(other / "icons" / "has space.svg", "<svg/>");
    check(run() == 1 && log_has("TESSERA_PACKAGE_ASSET_NAME") &&
              log_has("the character ` ` is not allowed"),
          "an asset name outside the embedded set's charset is rejected, naming the character");
    fs::remove(other / "icons" / "has space.svg");
    // #1727: export punctuation in an add-on asset name embeds like any other name.
    write_file(other / "icons" / "glow(1)@2x.svg", "<svg/>");
    check(run() == 0, "a parenthesized/@ add-on asset name merges: " + read_file(log));
    fs::remove(other / "icons" / "glow(1)@2x.svg");
    check(run() == 0, "distinct asset names merge: " + read_file(log));

    // Application-vs-add-on names (#1137): the application's own `tessera_embed_assets` manifest
    // is a CMake `name = path` file. A name it already embeds cannot also come from an add-on, in
    // either spelling order, because the two bundles are composed and the application keeps
    // control of its set.
    const fs::path app_manifest = work / "app.manifest";
    {
        write_file(app_manifest, "# application assets\nicons/a.svg = assets/icons/a.svg\n"
                                 "icons/app-only.svg = assets/icons/app-only.svg\n");
        asset_manifest_arg = "--asset-manifest " + quote(app_manifest.generic_string());
        check(run() == 1 && log_has("TESSERA_PACKAGE_COLLISION") &&
                  log_has("package `acme.glow`") && log_has("icons/a.svg") &&
                  log_has("application asset") && log_has(app_manifest.generic_string()),
              "an add-on asset whose name the application manifest already embeds collides, "
              "naming the manifest");
        // The reverse direction: the application's spelling is checked case-insensitively against
        // an add-on whose name is the lower-case normalized form.
        write_file(app_manifest, "icons/B.SVG = assets/icons/B.SVG\n");
        check(run() == 1 && log_has("TESSERA_PACKAGE_COLLISION") &&
                  log_has("package `acme.other`") && log_has("icons/b.svg") &&
                  log_has("icons/B.SVG") && log_has(app_manifest.generic_string()),
              "an application asset name matches an add-on's case-insensitively, naming both");
        write_file(app_manifest, "icons/app-only.svg = assets/icons/app-only.svg\n");
        check(run() == 0, "a disjoint application manifest merges: " + read_file(log));
        asset_manifest_arg =
            "--asset-manifest " + quote((work / "missing.manifest").generic_string());
        check(run() == 1 && log_has("TESSERA_ASSET_MANIFEST") && log_has("missing.manifest"),
              "an unreadable application manifest is reported, not ignored");
        asset_manifest_arg.clear();
    }

    // Shaders.
    const fs::path shaders_json = glow / "shaders" / "manifest.json";
    write_file(other / "tessera-package.json",
               R"({"name":"acme.other","version":"1.0.0","contributes":{)"
               R"("shaders":"shaders/manifest.json"}})");
    write_file(other / "shaders" / "manifest.json", shader_manifest("acme.glow"));
    write_file(other / "shaders" / "glow.vert", kVert);
    write_file(other / "shaders" / "glow.frag", kFrag);
    check(run() == 1 && log_has("TESSERA_PACKAGE_COLLISION") && log_has("acme.glow") &&
              log_has("package `acme.other`") && log_has("package `acme.glow`"),
          "two add-ons declaring one shader id collide");
    write_file(other / "shaders" / "manifest.json", shader_manifest("acme.dial"));
    check(run() == 0, "distinct shader ids merge: " + read_file(log));

    // WebGPU (ADR-049, #1137): `sources.webgpu` is embedded and registered with
    // webgpu::ShaderRegistry rather than only validated.
    write_file(other / "shaders" / "glow.wgsl", kWgsl);
    write_file(other / "shaders" / "manifest.json", shader_manifest_wgsl("acme.dial"));
    check(run() == 0, "a shader with WGSL sources merges: " + read_file(log));
    {
        std::string header;
        for (const fs::directory_entry& entry : fs::directory_iterator(output)) {
            if (entry.path().filename().string().ends_with("_add_on_shaders.hpp")) {
                header = read_file(entry.path());
            }
        }
        check(has(header, "kWgslModules") && has(header, "kWgsl_acme_dial") &&
                  has(header, "@vertex fn vs_main()") && has(header, "register_wgsl_shaders") &&
                  has(header, "\"vs_main\", \"fs_main\", \"\""),
              "the shader header embeds the WGSL, its entry points and the registry helper");
        check(!has(header, "kWgsl_acme_glow"), "a Vulkan-only shader contributes no WGSL module");
    }
    write_file(other / "shaders" / "manifest.json", shader_manifest("acme.dial"));
    write_file(other / "shaders" / "manifest.json", shader_manifest("Dial"));
    check(run() == 1 && log_has("TESSERA_PACKAGE_SHADER_ID"),
          "a shader id must be reverse-DNS lowercase");
    write_file(other / "shaders" / "manifest.json", shader_manifest("batched2d"));
    check(run() == 1 && log_has("TESSERA_PACKAGE_SHADER_ID"),
          "an id without a namespace (the framework's own shape) is rejected");
    write_file(other / "shaders" / "manifest.json", shader_manifest("tessera.glow"));
    check(run() == 1 && log_has("TESSERA_PACKAGE_RESERVED_ID"),
          "the tessera. shader namespace is reserved");
    write_file(other / "shaders" / "manifest.json", R"({"manifestVersion":2,"shaders":[]})");
    check(run() == 1 && log_has("TESSERA_SHADER_MANIFEST_INVALID") &&
              log_has("packages/other/shaders/manifest.json"),
          "an invalid shader manifest reports the schema's code and the file");
    write_file(other / "shaders" / "manifest.json", shader_manifest("acme.dial"));
    fs::remove(other / "shaders" / "glow.frag");
    check(run() == 1 && log_has("TESSERA_PACKAGE_CONTRIBUTION_MISSING") && log_has("glow.frag"),
          "a shader source that does not exist is reported");
    write_file(other / "shaders" / "glow.frag", kFrag);
    write_file(shaders_json, R"({"manifestVersion":1,"shaders":[{"name":"acme.glow",)"
                             R"("stages":["fragment"],"sources":{"vulkan":["glow.txt"]},)"
                             R"("tests":[{"name":"t"}]}]})");
    write_file(glow / "shaders" / "glow.txt", "x");
    check(run() == 1 && log_has("TESSERA_PACKAGE_SHADER_SOURCE"),
          "a Vulkan source glslc cannot stage by suffix is rejected");
    write_file(shaders_json, shader_manifest("acme.glow"));

    // Native paths.
    fs::remove(glow / "native" / "glow.cpp");
    check(run() == 1 && log_has("TESSERA_PACKAGE_CONTRIBUTION_MISSING") &&
              log_has("native.sources") && log_has("matches no file"),
          "a native source pattern that matches nothing is reported");
    write_file(glow / "native" / "glow.cpp", "int glow() { return 1; }\n");
    fs::remove_all(glow / "native" / "include");
    check(run() == 1 && log_has("TESSERA_PACKAGE_CONTRIBUTION_MISSING") &&
              log_has("native.include"),
          "a native include directory that does not exist is reported");
    write_file(glow / "native" / "include" / "acme" / "glow.hpp", "#pragma once\n");
    check(run() == 0, "the fixture is valid again: " + read_file(log));

    if (failures != 0) {
        tessera::testing::err() << "add_on_resources_cli: " << failures << " failure(s)\n";
        return 1;
    }
    fs::remove_all(work, ignored);
    tessera::testing::out() << "add_on_resources_cli: ok\n";
    return 0;
}
