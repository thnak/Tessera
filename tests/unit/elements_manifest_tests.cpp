// SPDX-License-Identifier: MIT
//
// The elements manifest reader and `elements.d.ts` (ADR-082 slice 3,
// docs/specs/custom-elements-v1.md section 3): a valid manifest, one case per
// `TESSERA_ELEMENT_MANIFEST_*` code, and the typings text.

#include "elements_manifest.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli::internal;

int failures = 0;

void check(bool condition, std::string_view name) {
    if (!condition) {
        std::cerr << "FAIL " << name << "\n";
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

    if (failures != 0) {
        std::cerr << "elements_manifest: " << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "elements_manifest: ok\n";
    return 0;
}
