// SPDX-License-Identifier: MIT

// `elements.json` reading and `elements.d.ts` (ADR-082 slice 3, custom elements slice 6); see
// elements_manifest.hpp and elements_manifest_internal.hpp.

#include "elements_manifest_internal.hpp"
#include "tessera/compiler/spelling.hpp"
#include "tessera/harness/json_parse.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace json = tessera::harness;

constexpr std::size_t kMaxElements = 256;

std::string ts_type(std::string_view type) {
    if (type.ends_with("[]")) {
        return "(" + ts_type(type.substr(0, type.size() - 2)) + ")[]";
    }
    if (type == "bool") {
        return "boolean";
    }
    if (type == "int" || type == "float") {
        return "number";
    }
    if (type == "vec2") {
        return "[number, number]";
    }
    if (type == "vec3") {
        return "[number, number, number]";
    }
    if (type == "vec4") {
        return "[number, number, number, number]";
    }
    if (type == "mat4") {
        return "number[]";
    }
    if (type == "node") {
        return "unknown";
    }
    return "string"; // string, color, texture and buffer (resource ids) are text in TSX
}

std::string quoted(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
        }
        out += c;
    }
    return out + "\"";
}

// `text` on one line of a `//` comment: a newline or carriage return would end the comment and let
// the rest of the value be parsed as declarations (#1477).
std::string escaped_line(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        if (c == '\n') {
            out += "\\n";
        } else if (c == '\r') {
            out += "\\r";
        } else if (static_cast<unsigned char>(c) < 0x20) {
            out += '?';
        } else {
            out += c;
        }
    }
    return out;
}

} // namespace

std::expected<std::vector<ElementEntry>, ElementsError>
parse_elements_manifest(std::string_view text) {
    const auto parsed = json::parse_json(text);
    if (!parsed || !parsed->is_object()) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", "the file is not a JSON object"));
    }
    if (std::optional<ElementsError> unknown =
            reject_unknown(*parsed, {"elementsVersion", "elements"}, "elements.json")) {
        return std::unexpected(std::move(*unknown));
    }
    const json::JsonValue* version = parsed->find("elementsVersion");
    if (version == nullptr || !version->as_integer()) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    "`elementsVersion` is required and must be an integer"));
    }
    if (*version->as_integer() != 1) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_VERSION", "`elementsVersion` must be 1"));
    }
    const json::JsonValue* elements = parsed->find("elements");
    if (elements == nullptr || !elements->is_array()) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", "`elements` is required and must be an array"));
    }
    if (elements->size() > kMaxElements) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", "the manifest has too many elements"));
    }
    std::vector<ElementEntry> out;
    out.reserve(elements->size());
    std::size_t index = 0;
    for (const json::JsonValue& node : *elements->as_array()) {
        auto entry = read_element_entry(node, "elements[" + std::to_string(index++) + "]");
        if (!entry) {
            return std::unexpected(entry.error());
        }
        if (std::ranges::find(out, entry->id, &ElementEntry::id) != out.end()) {
            return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_DUPLICATE",
                                        "element `" + entry->id + "` is declared twice"));
        }
        out.push_back(std::move(*entry));
    }
    return out;
}

std::string write_elements_typings(const std::vector<ElementEntry>& elements) {
    std::string out = "// Generated from the elements manifests by tessera_codegen. Do not edit.\n"
                      "// Types the props and events of every custom element TSX may name.\n";
    std::string map = "\nexport interface ElementProps {\n";
    std::size_t index = 0;
    for (const ElementEntry& element : elements) {
        const std::string name = "Element" + std::to_string(index++) + "Props";
        // The parser already restricts `id` to an identifier; escaping it here means a value that
        // reached this point another way still cannot leave the comment or the key (#1477).
        out += "\n// " + escaped_line(element.id) + "\nexport interface " + name + " {\n";
        for (const ElementProp& prop : element.props) {
            out +=
                "  " + prop.name + (prop.required ? "" : "?") + ": " + ts_type(prop.type) + ";\n";
        }
        for (const ElementEvent& event : element.events) {
            std::string payload = "{";
            for (std::size_t i = 0; i < event.payload.size(); ++i) {
                payload += (i == 0 ? " " : ", ") + event.payload[i].first + ": " +
                           ts_type(event.payload[i].second);
            }
            payload += event.payload.empty() ? "}" : " }";
            std::string handler = event.name;
            handler[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(handler[0])));
            out += "  on" + handler + "?: (event: " + payload + ") => void;\n";
        }
        out += "}\n";
        map += "  " + quoted(element.id) + ": " + name + ";\n";
    }
    out += map + "}\n\n";
    out += "export declare function CustomElement<K extends keyof ElementProps>(\n"
           "  props: { element: K } & ElementProps[K]\n): null;\n";
    return out;
}

} // namespace tessera::compiler::codegen::cli::internal
