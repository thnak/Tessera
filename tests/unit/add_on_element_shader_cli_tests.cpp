// SPDX-License-Identifier: MIT
//
// Custom-element shader references resolved through the real driver (issue #1137,
// docs/specs/add-on-manifest-v1.md, docs/specs/custom-elements-v1.md section 3): an element's
// `pipeline.shader` (and every entry of `shaders`) that names an add-on id is checked against the
// merged add-on shader table at compile time. A resolved reference makes `elements.g.cpp` name
// the add-on header's `kShaderId_`/`kSpirv_` symbols; an unknown id, a shader from another add-on
// and a shader with no graphics SPIR-V are named diagnostics, not link errors.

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
    command = "call ";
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
// The WebGPU source only has to exist and be non-empty for the compiler's resolution; it is not
// validated here (the mapping test exercises the embedded module).
constexpr std::string_view kWgsl =
    "@vertex\nfn vs_main(@location(0) position: vec2<f32>) -> @builtin(position) vec4<f32> "
    "{ return vec4<f32>(position, 0.0, 1.0); }\n"
    "@fragment\nfn fs_main() -> @location(0) vec4<f32> { return vec4<f32>(1.0); }\n";

// A valid add-on shader entry: a vertex+fragment pair, one `float2` position attribute. `webgpu`
// adds the `sources.webgpu` module and the entry map the WebGPU lane resolves (issue #1137).
[[nodiscard]] std::string shader_manifest(std::string_view id, std::string_view extra_stage,
                                          bool webgpu = true) {
    return R"({"manifestVersion":1,"shaders":[{"name":")" + std::string(id) +
           R"(","stages":["vertex","fragment"],)"
           R"("entry":{"vertex":"vs_main","fragment":"fs_main"},)" +
           (webgpu ? R"("sources":{"vulkan":[)" + std::string(extra_stage) +
                         R"(],"webgpu":["glow.wgsl"]},)"
                   : R"("sources":{"vulkan":[)" + std::string(extra_stage) + R"(]},)") +
           R"("vertexLayout":[{"location":0,"format":"float2","semantic":"position"}],)"
           R"("tests":[{"name":"glow_smoke"}]}]})";
}

[[nodiscard]] std::string element_entry(std::string_view id, std::string_view shader,
                                        std::string_view source, std::string_view platforms = {}) {
    return R"({"id":")" + std::string(id) + R"(","cppClass":"fixture::Element",)" +
           R"("source":")" + std::string(source) + R"(","shaders":[")" + std::string(shader) +
           R"("],"pipeline":{"shader":")" + std::string(shader) +
           R"("},"render":{"mode":"onDemand"},)" +
           (platforms.empty() ? std::string()
                              : R"("platforms":[)" + std::string(platforms) + "],") +
           R"("test":{"unit":true}})";
}

[[nodiscard]] std::string elements_manifest(std::string_view entries) {
    return R"({"elementsVersion":1,"elements":[)" + std::string(entries) + "]}";
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        tessera::testing::err() << "usage: add_on_element_shader_cli_tests <codegen-cli>\n";
        return 2;
    }
    const std::string cli = argv[1];
    std::error_code ignored;
    const fs::path work = fs::current_path(ignored) / "add-on-element-shader-scratch";
    fs::remove_all(work, ignored);
    fs::create_directories(work);
    const fs::path project = work / "project";
    const fs::path log = work / "cli.log";

    const fs::path glow = project / "packages" / "glow";
    const fs::path other = project / "packages" / "other";
    write_file(project / "ui" / "App.tsx", kApp);
    write_file(project / "tessera.json",
               R"({"schemaVersion":3,"app":{"namespace":"factory"},"packages":[)"
               R"({"name":"acme.glow","root":"packages/glow"},)"
               R"({"name":"acme.other","root":"packages/other"}]})");
    write_file(glow / "tessera-package.json",
               R"({"name":"acme.glow","version":"1.0.0","contributes":{)"
               R"("elements":"ui/elements.json","shaders":"shaders/manifest.json"}})");
    write_file(glow / "shaders" / "manifest.json",
               shader_manifest("acme.glowshader", R"("glow.vert","glow.frag")"));
    write_file(glow / "shaders" / "glow.vert", kVert);
    write_file(glow / "shaders" / "glow.frag", kFrag);
    write_file(glow / "shaders" / "glow.wgsl", kWgsl);
    write_file(other / "tessera-package.json",
               R"({"name":"acme.other","version":"1.0.0","contributes":{)"
               R"("shaders":"shaders/manifest.json"}})");
    write_file(other / "shaders" / "manifest.json",
               shader_manifest("acme.othershader", R"("other.vert","other.frag")"));
    write_file(other / "shaders" / "other.vert", kVert);
    write_file(other / "shaders" / "other.frag", kFrag);
    write_file(other / "shaders" / "glow.wgsl", kWgsl);
    // The application's own element may name an add-on shader (the application owns the
    // composition); an add-on element may name only its own (checked below). It is marked
    // Vulkan-only so the WebGPU-capable add-on element below is the one the WGSL check reports.
    write_file(project / "ui" / "elements.json",
               elements_manifest(element_entry("acme.AppQuad", "acme.glowshader",
                                               "ui/elements/AppQuad.cpp", R"("linux")")));

    int count = 0;
    fs::path output;
    const auto run = [&] {
        output = work / ("out-" + std::to_string(++count));
        return run_cli(cli,
                       "--write --namespace factory --out " + quote(output.generic_string()) +
                           " --root " + quote(project.generic_string()) + ' ' +
                           quote((project / "ui" / "App.tsx").generic_string()),
                       log);
    };
    const auto log_has = [&](std::string_view text) { return has(read_file(log), text); };
    const auto write_glow_element = [&](std::string_view shader) {
        write_file(glow / "ui" / "elements.json",
                   elements_manifest(element_entry("acme.Gauge", shader, "ui/elements/Gauge.cpp")));
    };

    // 1. A resolved reference: the generated registry names the add-on symbols and the layout.
    write_glow_element("acme.glowshader");
    check(run() == 0, "a reference to the add-on's own shader resolves: " + read_file(log));
    const std::string registry = read_file(output / "elements.g.cpp");
    check(has(registry, "#include \"factory_add_on_shaders.hpp\""),
          "the registry includes the add-on shader header");
    check(has(registry, "::factory_add_on::kShaderId_acme_glowshader"),
          "the pipeline names the add-on shader id symbol");
    check(has(registry, "::factory_add_on::kSpirv_acme_glowshader_0") &&
              has(registry, "::factory_add_on::kSpirv_acme_glowshader_1"),
          "the pipeline names the vertex and fragment SPIR-V arrays");
    check(has(registry, "shader.vertex_stride = 8U") && has(registry, "VertexFormat::Float2"),
          "the shader manifest's vertex layout becomes the pipeline layout");
    // The WebGPU lane's half of the same reference (issue #1137): the embedded WGSL module and
    // the manifest's entry points, the `kWgslModules` shape the registry registers.
    check(has(registry, "shader.webgpu.source = ::factory_add_on::kWgsl_acme_glowshader"),
          "the pipeline names the add-on WGSL module");
    check(has(registry, "shader.webgpu.vertex_entry = \"vs_main\"") &&
              has(registry, "shader.webgpu.fragment_entry = \"fs_main\""),
          "the pipeline carries the shader manifest's WGSL entry points");
    check(has(registry, "element.shader_pipeline = std::move(shader)"),
          "both the application element and the add-on element carry the resolved pipeline");

    // 2. An unknown reverse-DNS id is a named diagnostic.
    write_glow_element("acme.missing");
    check(run() != 0, "an unknown shader id fails the run");
    check(log_has("TESSERA_ELEMENT_SHADER_UNKNOWN") && log_has("acme.missing"),
          "the diagnostic names the code and the unknown id");

    // 3. A shader contributed by a different add-on is refused for an add-on element.
    write_glow_element("acme.othershader");
    check(run() != 0, "a cross-add-on shader reference fails the run");
    check(log_has("TESSERA_ELEMENT_SHADER_OWNER") && log_has("acme.othershader"),
          "the diagnostic names the code and the foreign id");

    // 4. A shader with no graphics SPIR-V (here: no fragment source) is refused by name.
    write_glow_element("acme.glowshader");
    write_file(glow / "shaders" / "manifest.json",
               shader_manifest("acme.glowshader", R"("glow.vert")"));
    check(run() != 0, "a shader without a fragment source fails the run");
    check(log_has("TESSERA_ELEMENT_SHADER_STAGE") && log_has("acme.glowshader"),
          "the diagnostic names the code and the shader");

    // 5. An element that supports WebGPU may not name a shader with no `sources.webgpu`.
    write_glow_element("acme.glowshader");
    write_file(glow / "shaders" / "manifest.json",
               shader_manifest("acme.glowshader", R"("glow.vert","glow.frag")", false));
    check(run() != 0, "a shader with no WGSL source fails a WebGPU-capable element");
    check(log_has("TESSERA_ELEMENT_SHADER_WGSL_MISSING") && log_has("acme.glowshader"),
          "the diagnostic names the code and the WGSL-less shader");

    // 6. A Vulkan-only element (its `platforms` excludes `webgpu`) may name that same shader.
    write_file(glow / "ui" / "elements.json",
               elements_manifest(element_entry("acme.Gauge", "acme.glowshader",
                                               "ui/elements/Gauge.cpp", R"("linux")")));
    check(run() == 0, "a Vulkan-only element resolves a shader without WGSL: " + read_file(log));
    const std::string native_only = read_file(output / "elements.g.cpp");
    check(!has(native_only, "shader.webgpu.source"),
          "a Vulkan-only element's pipeline carries no WGSL program");

    if (failures != 0) {
        tessera::testing::err() << "add_on_element_shader_cli: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "add_on_element_shader_cli: ok\n";
    return 0;
}
