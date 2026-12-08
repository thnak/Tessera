// SPDX-License-Identifier: MIT

// `elements.json` reading and `elements.d.ts` (ADR-082 slice 3); see elements_manifest.hpp.

#include "elements_manifest.hpp"
#include "tessera/compiler/spelling.hpp"
#include "tessera/harness/json_parse.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace json = tessera::harness;

constexpr std::array<std::string_view, 12> kPropTypes = {"bool",  "int",     "float",  "string",
                                                         "color", "vec2",    "vec3",   "vec4",
                                                         "mat4",  "texture", "buffer", "node"};
constexpr std::array<std::string_view, 8> kPayloadScalars = {"bool", "int",  "float", "string",
                                                             "vec2", "vec3", "vec4",  "color"};

ElementsError fail(std::string code, std::string text) {
    return ElementsError{std::move(code), std::move(text)};
}

bool is_identifier(std::string_view text) {
    return !text.empty() &&
           (std::isalpha(static_cast<unsigned char>(text.front())) != 0 || text.front() == '_') &&
           std::ranges::all_of(text, [](char c) {
               return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
           });
}

bool is_payload_type(std::string_view type) {
    if (type.ends_with("[]")) {
        type.remove_suffix(2);
    }
    return std::ranges::find(kPayloadScalars, type) != kPayloadScalars.end();
}

std::expected<std::string, ElementsError>
string_field(const json::JsonValue& object, std::string_view key, const std::string& where) {
    const json::JsonValue* value = object.find(key);
    if (value == nullptr || !value->is_string() || value->as_string()->empty()) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    where + ": `" + std::string(key) +
                                        "` is required and must be a non-empty string"));
    }
    return std::string(*value->as_string());
}

std::expected<ElementEvent, ElementsError> read_event(const json::JsonValue& node,
                                                      const std::string& where) {
    if (!node.is_object()) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + ": an event must be an object"));
    }
    ElementEvent event;
    auto name = string_field(node, "name", where);
    if (!name) {
        return std::unexpected(name.error());
    }
    event.name = *name;
    if (!is_identifier(event.name)) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    where + ": an event name must be an identifier"));
    }
    const json::JsonValue* payload = node.find("payload");
    if (payload == nullptr) {
        return event;
    }
    if (!payload->is_object()) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    where + ": `payload` must be an object of field types"));
    }
    for (const auto& [field, type_node] : *payload->as_object()) {
        const std::optional<std::string_view> type = type_node.as_string();
        if (!type || !is_payload_type(*type) || !is_identifier(field)) {
            return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                                        where + ": payload field `" + field +
                                            "` needs an identifier name and a scalar or vector "
                                            "type (or an array of one)"));
        }
        event.payload.emplace_back(field, std::string(*type));
    }
    return event;
}

std::expected<ElementEntry, ElementsError> read_element(const json::JsonValue& node,
                                                        const std::string& where) {
    if (!node.is_object()) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + " must be an object"));
    }
    ElementEntry entry;
    const std::array<std::pair<std::string_view, std::string*>, 3> required = {
        {{"id", &entry.id}, {"cppClass", &entry.cpp_class}, {"source", &entry.source}}};
    for (const auto& [key, target] : required) {
        auto text = string_field(node, key, where);
        if (!text) {
            return std::unexpected(text.error());
        }
        *target = std::move(*text);
    }
    // All three reach generated text: `id` becomes `elements.d.ts` (`ElementProps` keys and a
    // comment), `cppClass` a C++ type and `source` a project path. They are untrusted project input
    // (docs/design/security.md section 4.1), so each is checked against its grammar here (#1477).
    // A dotted identifier namespaces an add-on's elements (`acme.Gauge`); every other byte that
    // could end the comment or the key is rejected.
    if (!spelling::is_dotted_identifier(entry.id)) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                 where + ": element `id` must be a dotted identifier, not `" + entry.id + "`"));
    }
    const std::string named = where + " (`" + entry.id + "`)";
    if (!spelling::is_cpp_type_spelling(entry.cpp_class)) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    named +
                                        ": `cppClass` must be a qualified C++ class spelling, "
                                        "not `" +
                                        entry.cpp_class + "`"));
    }
    if (!spelling::is_include_path(entry.source)) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    named +
                                        ": `source` must be a project-relative path with no "
                                        "`..`, `\"` or newline, not `" +
                                        entry.source + "`"));
    }
    if (const json::JsonValue* props = node.find("props"); props != nullptr) {
        if (!props->is_array()) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", named + ": `props` must be an array"));
        }
        for (const json::JsonValue& prop : *props->as_array()) {
            if (!prop.is_object()) {
                return std::unexpected(
                    fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", named + ": a prop must be an object"));
            }
            auto name = string_field(prop, "name", named);
            auto type = string_field(prop, "type", named);
            if (!name || !type) {
                return std::unexpected(!name ? name.error() : type.error());
            }
            if (std::ranges::find(kPropTypes, *type) == kPropTypes.end() || !is_identifier(*name)) {
                return std::unexpected(
                    fail("TESSERA_ELEMENT_MANIFEST_TYPE", named + ": prop `" + *name +
                                                              "` has an invalid name "
                                                              "or the type `" +
                                                              *type + "`"));
            }
            if (std::ranges::find(entry.props, *name, &ElementProp::name) != entry.props.end()) {
                return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_DUPLICATE",
                                            named + ": prop `" + *name + "` is declared twice"));
            }
            entry.props.push_back({*name, *type, prop.find("default") == nullptr});
        }
    }
    if (const json::JsonValue* events = node.find("events"); events != nullptr) {
        if (!events->is_array()) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", named + ": `events` must be an array"));
        }
        for (const json::JsonValue& event_node : *events->as_array()) {
            auto event = read_event(event_node, named);
            if (!event) {
                return std::unexpected(event.error());
            }
            if (std::ranges::find(entry.events, event->name, &ElementEvent::name) !=
                entry.events.end()) {
                return std::unexpected(
                    fail("TESSERA_ELEMENT_MANIFEST_DUPLICATE",
                         named + ": event `" + event->name + "` is declared twice"));
            }
            entry.events.push_back(std::move(*event));
        }
    }
    return entry;
}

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

// `text` on one line of a `//` comment: a newline or a carriage return would end the comment and
// let the rest of the value be parsed as declarations (#1477).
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
    std::vector<ElementEntry> out;
    std::size_t index = 0;
    for (const json::JsonValue& node : *elements->as_array()) {
        auto entry = read_element(node, "elements[" + std::to_string(index++) + "]");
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
