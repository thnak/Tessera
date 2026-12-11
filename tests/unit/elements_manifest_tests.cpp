// SPDX-License-Identifier: MIT
//
// The elements manifest reader and `elements.d.ts` (ADR-082 slice 3,
// docs/specs/custom-elements-v1.md section 3): a valid manifest, one case per
// `TESSERA_ELEMENT_MANIFEST_*` code, and the typings text.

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

constexpr std::string_view kGauge =
    R"({"id":"Gauge","cppClass":"app::Gauge","source":"ui/elements/Gauge.cpp",)"
    R"("props":[{"name":"value","type":"float"},{"name":"tint","type":"color","default":"#fff"},)"
    R"({"name":"pos","type":"vec3","default":[0,0,0]}],)"
    R"("events":[{"name":"select","payload":{"id":"int","path":"vec2[]"}}],)"
    R"("pipeline":{"shader":"x"},"render":{"mode":"onDemand"}})";

} // namespace

int main() {
    const auto parsed = cli::parse_elements_manifest(wrap(kGauge));
    check(parsed && parsed->size() == 1, "a valid manifest parses");
    if (parsed && parsed->size() == 1) {
        const cli::ElementEntry& e = parsed->front();
        check(e.id == "Gauge" && e.cpp_class == "app::Gauge" && e.props.size() == 3 &&
                  e.props[0].required && !e.props[1].required && e.events.size() == 1,
              "fields are read, a default makes a prop optional");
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
    check(cli::parse_elements_manifest(R"({"elementsVersion":1,"elements":[]})")->empty(),
          "an empty list is a project with no elements");

    check(code_of("nope") == "TESSERA_ELEMENT_MANIFEST_SYNTAX", "not JSON");
    check(code_of(R"({"elements":[]})") == "TESSERA_ELEMENT_MANIFEST_SYNTAX", "missing version");
    check(code_of(R"({"elementsVersion":2,"elements":[]})") == "TESSERA_ELEMENT_MANIFEST_VERSION",
          "version 2");
    check(code_of(R"({"elementsVersion":1})") == "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "missing elements");
    check(code_of(wrap(R"({"id":"A","cppClass":"a::A"})")) == "TESSERA_ELEMENT_MANIFEST_SYNTAX",
          "missing source");
    check(code_of(wrap(
              R"({"id":"A","cppClass":"a::A","source":"s","props":[{"name":"x","type":"fn"}]})")) ==
              "TESSERA_ELEMENT_MANIFEST_TYPE",
          "unknown prop type");
    check(
        code_of(wrap(
            R"({"id":"A","cppClass":"a::A","source":"s","events":[{"name":"e","payload":{"x":"mat4"}}]})")) ==
            "TESSERA_ELEMENT_MANIFEST_TYPE",
        "payload type outside the spec");
    check(code_of(wrap(R"({"id":"A","cppClass":"a::A","source":"s","props":[)"
                       R"({"name":"x","type":"int"},{"name":"x","type":"int"}]})")) ==
              "TESSERA_ELEMENT_MANIFEST_DUPLICATE",
          "duplicate prop");
    check(code_of(wrap(std::string(kGauge) + "," + std::string(kGauge))) ==
              "TESSERA_ELEMENT_MANIFEST_DUPLICATE",
          "duplicate element id");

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
    check(code_of(wrap(R"({"id":"acme.Gauge","cppClass":"app::Gauge","source":"s.cpp"})")) == "",
          "a dotted element id is accepted");
    check(
        code_of(wrap(R"({"id":"Gauge","cppClass":"app::Gauge\"; int x; //","source":"s.cpp"})")) ==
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
    check(code_of(wrap(
              R"({"id":"Gauge","cppClass":"::app::elements::Gauge","source":"ui/e/Gauge.cpp"})")) ==
              "",
          "a qualified class and a nested source path are accepted");
    // The typings escape an id that reached them another way (hand-built entries) so the comment
    // cannot end and the following text cannot be read as declarations.
    {
        const std::string entry =
            R"({"elementsVersion":1,"elements":[{"id":"Gauge","cppClass":"app::Gauge",)"
            R"("source":"s.cpp"}]})";
        auto hand_built = cli::parse_elements_manifest(entry);
        if (hand_built && hand_built->size() == 1) {
            (*hand_built)[0].id = "x\nlet injected = 1;";
            const std::string ts = cli::write_elements_typings(*hand_built);
            check(ts.find("// x\\nlet injected = 1;\n") != std::string::npos,
                  "a hand-built id is escaped onto one comment line");
        } else {
            check(false, "the typings fixture parses");
        }
    }

    if (failures != 0) {
        tessera::testing::err() << "elements_manifest: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "elements_manifest: ok\n";
    return 0;
}
