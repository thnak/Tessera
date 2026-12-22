// SPDX-License-Identifier: MIT
//
// The elements manifest reader and `elements.d.ts` (ADR-082 slice 3,
// docs/specs/custom-elements-v1.md section 3): a valid manifest, one case per
// `TESSERA_ELEMENT_MANIFEST_*` code, the full schema, the registry writer text.

#include "elements_manifest.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli::internal;

int failures = 0;

void check(bool condition, std::string_view name) {
    if (!condition) {
        tessera::testing::err() << "FAIL " << name << "\n";
        ++failures;
    }
}

std::string code_of(std::string_view text) {
    const auto parsed = cli::parse_elements_manifest(text);
    return parsed ? std::string() : parsed.error().code;
}

std::string wrap(std::string_view element) {
    return R"({"elementsVersion":1,"elements":[)" + std::string(element) + "]}";
}

constexpr std::string_view kMinimalTail =
    R"(,"shaders":["x"],"pipeline":{"shader":"x"},"render":{}})";

std::string minimal_element(std::string_view body) {
    return "{" + std::string(body) + std::string(kMinimalTail);
}

std::string render_element(std::string_view render) {
    return std::string(R"({"id":"A","cppClass":"a::A","source":"ui/s",)") +
           R"("shaders":["x"],"pipeline":{"shader":"x"},"render":)" + std::string(render) + "}";
}

constexpr std::string_view kGauge =
    R"({"id":"Gauge","cppClass":"app::Gauge","source":"ui/elements/Gauge.cpp",)"
    R"("props":[{"name":"value","type":"float"},{"name":"tint","type":"color","default":"#fff"},)"
    R"({"name":"pos","type":"vec3","default":[0,0,0]}],)"
    R"("events":[{"name":"select","payload":{"id":"int","path":"vec2[]"}}],)"
    R"("shaders":["x"],"pipeline":{"shader":"x"},"render":{"mode":"onDemand"}})";

constexpr std::string_view kFull =
    R"({"id":"acme.Waterfall","cppClass":"app::Waterfall3D","source":"ui/elements/Waterfall.cpp",)"
    R"("props":[)"
    R"({"name":"intensity","type":"float","default":0.8,"min":0.0,"max":1.0},)"
    R"({"name":"camera","type":"string","default":"main"},)"
    R"({"name":"count","type":"int","min":1},)"
    R"({"name":"mesh","type":"buffer","default":7}],)"
    R"("events":[{"name":"select","payload":{"id":"int","position":"vec3"}}],)"
    R"("input":["pointer","wheel","key","text","gamepad","pinch","rotate"],"focusable":true,)"
    R"("semantics":{"role":"image","name":"Waterfall 3D","value":"0","description":"a 3D view"},)"
    R"("shaders":["water","water2"],)"
    R"("pipeline":{"shader":"water","topology":"triangle_list","depthTest":true,)"
    R"("depthWrite":true,"depthCompare":"less","cull":"back","blend":"opaque"},)"
    R"("render":{"composition":"offscreen","mode":"onDemand","colorFormat":"rgba8_unorm",)"
    R"("depthFormat":"d32_float","samples":4,"maxPixelSize":[1024,2048]},)"
    R"("test":{"unit":true,"headless":["structural","golden"],"snapshot":true},)"
    R"("platforms":["linux","windows"]})";

} // namespace

int main() {
    const auto parsed = cli::parse_elements_manifest(wrap(kGauge));
    check(parsed && parsed->size() == 1, "a valid manifest parses");
    if (parsed && parsed->size() == 1) {
        const cli::ElementEntry& e = parsed->front();
        check(e.id == "Gauge" && e.cpp_class == "app::Gauge" && e.props.size() == 3 &&
                  e.props[0].required && !e.props[1].required && e.events.size() == 1,
              "fields are read, a default makes a prop optional");
        check(e.props[1].default_cpp ==
                  "tessera::element::PropertyValue::color(tessera::element::Vec4Value{1.0F, 1.0F, "
                  "1.0F, 1.0F})",
              "a color default is a C++ factory expression");
        check(e.props[2].default_cpp ==
                  "tessera::element::PropertyValue::vec3(tessera::element::Vec3Value{0.0F, 0.0F, "
                  "0.0F})",
              "a vector default spells its factories and literals");
        const std::string ts = cli::write_elements_typings(*parsed);
        check(ts.find("  value: number;") != std::string::npos &&
                  ts.find("  tint?: string;") != std::string::npos &&
                  ts.find("  pos?: [number, number, number];") != std::string::npos &&
                  ts.find(
                      "onSelect?: (event: { id: number, path: ([number, number])[] }) => void;") !=
                      std::string::npos &&
                  ts.find("\"Gauge\": Element0Props;") != std::string::npos &&
                  ts.find("export declare function CustomElement<K extends keyof ElementProps>(") !=
                      std::string::npos,
              "typings spell props, events and the CustomElement overload");
    }
    const auto full = cli::parse_elements_manifest(wrap(kFull));
    check(full && full->size() == 1, "the full manifest schema parses");
    if (full && full->size() == 1) {
        const cli::ElementEntry& e = full->front();
        check(e.input.size() == 7 && e.focusable && e.semantics_role == "image" &&
                  e.semantics_name == "Waterfall 3D" && e.semantics_value == "0" &&
                  e.semantics_description == "a 3D view" && e.shaders.size() == 2 &&
                  e.pipeline_shader == "water" && e.pipeline_depth_test && e.pipeline_depth_write &&
                  e.pipeline_depth_compare == "less" && e.pipeline_cull == "back" &&
                  e.pipeline_blend == "opaque" && e.render_samples == 4 &&
                  e.render_max_pixel_width == 1024 && e.render_max_pixel_height == 2048 &&
                  e.render_depth_format == "d32_float" && e.test_unit && e.test_structural &&
                  e.test_golden && e.test_snapshot && e.platforms.size() == 2 &&
                  e.props[0].min_value &&
                  e.props[1].default_cpp == "tessera::element::PropertyValue::text(\"main\")" &&
                  e.props[2].min_value && !e.props[2].max_value &&
                  e.props[3].default_cpp ==
                      "tessera::element::PropertyValue::resource(static_cast<std::uint64_t>(7))",
              "every manifest section is read");
    }
    const auto defaults = cli::parse_elements_manifest(
        wrap(minimal_element(R"("id":"A","cppClass":"a::A","source":"ui/a.cpp")")));
    check(defaults && defaults->size() == 1 && defaults->front().input.empty() &&
              !defaults->front().focusable &&
              defaults->front().pipeline_topology == "triangle_list" &&
              !defaults->front().pipeline_depth_test && !defaults->front().test_golden &&
              defaults->front().render_samples == 1 && defaults->front().platforms.empty(),
          "optional sections default");
    check(cli::parse_elements_manifest(R"({"elementsVersion":1,"elements":[]})")->empty(),
          "an empty list is a project with no elements");

    check(code_of("nope") == "TESSERA_ELEMENT_MANIFEST_SYNTAX", "not JSON");
    check(code_of(R"({"elements":[]})") == "TESSERA_ELEMENT_MANIFEST_SYNTAX", "missing version");
    check(code_of(R"({"elementsVersion":2,"elements":[]})") == "TESSERA_ELEMENT_MANIFEST_VERSION",
          "version 2");
    check(code_of(R"({"elementsVersion":1})") == "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "missing elements");
    check(code_of(R"({"elementsVersion":1,"elements":[],"extra":1})") ==
              "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "unknown top-level field");
    check(code_of(wrap(R"({"id":"A","cppClass":"a::A"})")) == "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "missing source");
    check(code_of(wrap(minimal_element(R"("id":"A","cppClass":"a::A","source":"s.cpp")"))) ==
              "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "source outside ui/");
    check(code_of(wrap(R"({"id":"A","cppClass":"a::A","source":"ui/s",)"
                       R"("props":[{"name":"x","type":"fn"}]})")) ==
              "TESSERA_ELEMENT_MANIFEST_TYPE",
          "unknown prop type");
    check(
        code_of(wrap(
            R"({"id":"A","cppClass":"a::A","source":"ui/s","events":[{"name":"e","payload":{"x":"mat4"}}]})")) ==
            "TESSERA_ELEMENT_MANIFEST_TYPE",
        "payload type outside the spec");
    check(code_of(wrap(R"({"id":"A","cppClass":"a::A","source":"ui/s","props":[)"
                       R"({"name":"x","type":"int"},{"name":"x","type":"int"}]})")) ==
              "TESSERA_ELEMENT_MANIFEST_DUPLICATE",
          "duplicate prop");
    check(code_of(wrap(std::string(kGauge) + "," + std::string(kGauge))) ==
              "TESSERA_ELEMENT_MANIFEST_DUPLICATE",
          "duplicate element id");

    // Full schema validation beyond ADR-082's first reader.
    check(code_of(wrap(minimal_element(R"("id":"A","cppClass":"a::A","source":"ui/s")"))) == "",
          "a minimal element is valid");
    check(code_of(wrap(R"({"id":"A","cppClass":"a::A","source":"ui/s","pipeline":{}})")) ==
              "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "shaders is required");
    check(code_of(wrap(R"({"id":"A","cppClass":"a::A","source":"ui/s","shaders":["x"]})")) ==
              "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "pipeline is required");
    check(
        code_of(wrap(
            R"({"id":"A","cppClass":"a::A","source":"ui/s","shaders":["x"],"pipeline":{"shader":"x"}})")) ==
            "TESSERA_ELEMENT_MANIFEST_SYNTAX",
        "render is required");
    check(code_of(wrap(R"({"id":"A","cppClass":"a::A","source":"ui/s","shaders":["x"],)"
                       R"("pipeline":{"shader":"y"},"render":{}})")) ==
              "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "pipeline shader must be listed in shaders");
    check(
        code_of(wrap(minimal_element(R"("id":"A","cppClass":"a::A","source":"ui/s","extra":1)"))) ==
            "TESSERA_ELEMENT_MANIFEST_SYNTAX",
        "unknown element field");
    check(code_of(wrap(render_element(R"({"composition":"inline"})"))) ==
              "TESSERA_ELEMENT_MANIFEST_TYPE",
          "inline composition is rejected until implemented");
    check(code_of(wrap(render_element(R"({"mode":"sometimes"})"))) ==
              "TESSERA_ELEMENT_MANIFEST_TYPE",
          "unknown render mode");
    check(code_of(wrap(render_element(R"({"samples":2})"))) == "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "unsupported sample count");
    check(code_of(wrap(render_element(R"({"maxPixelSize":[0,1]})"))) ==
              "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "zero maxPixelSize");
    check(code_of(wrap(minimal_element(
              R"("id":"A","cppClass":"a::A","source":"ui/s","input":["pointer","pointer"])"))) ==
              "TESSERA_ELEMENT_MANIFEST_DUPLICATE",
          "duplicate input kind");
    check(code_of(wrap(minimal_element(
              R"("id":"A","cppClass":"a::A","source":"ui/s","input":["touch"])"))) ==
              "TESSERA_ELEMENT_MANIFEST_TYPE",
          "unknown input kind");
    check(
        code_of(wrap(minimal_element(
            R"("id":"A","cppClass":"a::A","source":"ui/s","props":[{"name":"key","type":"int"}])"))) ==
            "TESSERA_ELEMENT_MANIFEST_SYNTAX",
        "reserved prop name");
    check(
        code_of(wrap(minimal_element(R"("id":"A","cppClass":"a::A","source":"ui/s",)"
                                     R"("props":[{"name":"x","type":"int","min":2,"max":1}])"))) ==
            "TESSERA_ELEMENT_MANIFEST_TYPE",
        "min greater than max");
    check(code_of(wrap(
              minimal_element(R"("id":"A","cppClass":"a::A","source":"ui/s",)"
                              R"("props":[{"name":"x","type":"float","default":2,"max":1}])"))) ==
              "TESSERA_ELEMENT_MANIFEST_TYPE",
          "default out of bounds");
    check(code_of(wrap(minimal_element(
              R"("id":"A","cppClass":"a::A","source":"ui/s",)"
              R"j("props":[{"name":"x","type":"color","default":"rgb(1,2,3)"}])j"))) ==
              "TESSERA_ELEMENT_MANIFEST_TYPE",
          "color default must be hex");
    check(code_of(wrap(minimal_element(R"("id":"A","cppClass":"a::A","source":"ui/s",)"
                                       R"("props":[{"name":"x","type":"vec2","default":[1]}])"))) ==
              "TESSERA_ELEMENT_MANIFEST_TYPE",
          "vector default arity");
    check(
        code_of(wrap(minimal_element(R"("id":"A","cppClass":"a::A","source":"ui/s",)"
                                     R"("props":[{"name":"x","type":"texture","default":0}])"))) ==
            "TESSERA_ELEMENT_MANIFEST_TYPE",
        "resource default must be nonzero");
    check(code_of(wrap(minimal_element(R"("id":"A","cppClass":"a::A","source":"ui/s",)"
                                       R"("test":{"headless":["gpu"]})"))) ==
              "TESSERA_ELEMENT_MANIFEST_TYPE",
          "unknown headless capability");

    // Issue #1477: `id`, `cppClass` and `source` are untrusted project text that reaches
    // `elements.d.ts` and generated C++. Each is held to its grammar; a value that could leave a
    // comment, a key or a C++ declaration is a syntax error.
    check(code_of(wrap(R"({"id":"Gauge\n// injected","cppClass":"app::Gauge",)"
                       R"("source":"s.cpp"})")) == "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "an id with a newline is rejected");
    check(code_of(wrap(R"({"id":"a b","cppClass":"app::Gauge","source":"s.cpp"})")) ==
              "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "an id with a space is not an identifier");
    // A dotted id namespaces an add-on's element and is accepted.
    check(code_of(wrap(minimal_element(
              R"("id":"acme.Gauge","cppClass":"app::Gauge","source":"ui/s")"))) == "",
          "a dotted element id is accepted");
    check(code_of(
              wrap(R"({"id":"Gauge","cppClass":"app::Gauge\"; int x; //","source":"ui/s.cpp"})")) ==
              "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "a cppClass that injects a declaration is rejected");
    check(code_of(wrap(R"({"id":"Gauge","cppClass":"app::Gauge","source":"../../etc/passwd"})")) ==
              "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "a source with `..` is rejected");
    check(code_of(wrap(R"({"id":"Gauge","cppClass":"app::Gauge","source":"/etc/passwd"})")) ==
              "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "an absolute source is rejected");
    check(code_of(
              wrap(R"({"id":"Gauge","cppClass":"app::Gauge","source":"a.cpp\"\n#include <x>"})")) ==
              "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "a source that closes a string literal is rejected");
    // A valid qualified class and a nested source path still parse.
    check(code_of(wrap(minimal_element(
              R"("id":"Gauge","cppClass":"::app::elements::Gauge","source":"ui/e/Gauge.cpp")"))) ==
              "",
          "a qualified class and a nested source path are accepted");
    // The typings escape an id that reached them another way (hand-built entries) so the comment
    // cannot end and the following text cannot be read as declarations.
    {
        auto hand_built = cli::parse_elements_manifest(
            wrap(minimal_element(R"("id":"Gauge","cppClass":"app::Gauge","source":"ui/s.cpp")")));
        if (hand_built && hand_built->size() == 1) {
            (*hand_built)[0].id = "x\nlet injected = 1;";
            const std::string ts = cli::write_elements_typings(*hand_built);
            check(ts.find("// x\\nlet injected = 1;\n") != std::string::npos,
                  "a hand-built id is escaped onto one comment line");
        } else {
            check(false, "the typings fixture parses");
        }
    }
    // Registry text: deterministic, includes the element source once, defines the factory table
    // and the manifest table, and handles an empty list.
    {
        const auto registry = cli::parse_elements_manifest(wrap(kFull));
        if (registry && registry->size() == 1) {
            const std::string header = cli::write_elements_registry_header("app", *registry);
            const std::string source = cli::write_elements_registry("app", *registry);
            check(header.find("namespace app::gen::elements") != std::string::npos &&
                      header.find("manifests()") != std::string::npos &&
                      header.find("register_factories(") != std::string::npos,
                  "the generated registry header declares the namespace and entry points");
            check(
                source.find("#include \"elements.g.hpp\"") != std::string::npos &&
                    source.find("#include \"ui/elements/Waterfall.cpp\"") != std::string::npos &&
                    source.find("make_element_0") != std::string::npos &&
                    source.find("app::Waterfall3D") != std::string::npos &&
                    source.find("\"acme.Waterfall\"") != std::string::npos &&
                    source.find("element.semantics.role") != std::string::npos &&
                    source.find("element.input.push_back(tessera::element::InputKind::Gamepad)") !=
                        std::string::npos &&
                    source.find("element.input.push_back(tessera::element::InputKind::Rotate)") !=
                        std::string::npos &&
                    source.find("element.input.push_back(tessera::element::InputKind::Pinch)") !=
                        std::string::npos &&
                    source.find("kFactories") != std::string::npos &&
                    source.find("element.samples = 4U;") != std::string::npos &&
                    source.find("element.max_pixel_width = 1024U;") != std::string::npos &&
                    source.find("element.test.golden = true;") != std::string::npos &&
                    source.find("element.platforms.push_back(\"linux\")") != std::string::npos,
                "the generated registry source carries the manifest table and factories");
            check(source == cli::write_elements_registry("app", *registry),
                  "registry generation is deterministic");
            const std::string empty_source = cli::write_elements_registry("app", {});
            check(empty_source.find("kFactories") == std::string::npos &&
                      empty_source.find("return 0;") != std::string::npos,
                  "an empty registry registers nothing");
        } else {
            check(false, "the registry fixture parses");
        }
        const auto shared_sources = cli::parse_elements_manifest(
            wrap(std::string(kFull) + "," +
                 R"({"id":"Other","cppClass":"app::Other","source":"ui/elements/Waterfall.cpp",)"
                 R"("shaders":["x"],"pipeline":{"shader":"x"},"render":{}})"));
        if (shared_sources && shared_sources->size() == 2) {
            const std::string source = cli::write_elements_registry("app", *shared_sources);
            const std::size_t first = source.find("#include \"ui/elements/Waterfall.cpp\"");
            check(first != std::string::npos &&
                      source.find("#include \"ui/elements/Waterfall.cpp\"", first + 1) ==
                          std::string::npos,
                  "a source shared by two elements is included once");
        } else {
            check(false, "the shared-source registry fixture parses");
        }
    }

    if (failures != 0) {
        tessera::testing::err() << "elements_manifest: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "elements_manifest: ok\n";
    return 0;
}
