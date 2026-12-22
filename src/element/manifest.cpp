// SPDX-License-Identifier: MIT
//
// Runtime manifest validation (spec sections 3, 12); see manifest.hpp. The identifier, C++ type
// and include-path grammars mirror `tessera::compiler::spelling` (the header the compiler reader
// uses) so the runtime accepts exactly what the compiler accepts, without linking the codegen CLI.

#include "tessera/element/manifest.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace tessera::element {
namespace {

bool is_ident_start(char character) {
    return (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z') ||
           character == '_';
}

bool is_ident_char(char character) {
    return is_ident_start(character) || (character >= '0' && character <= '9');
}

bool is_identifier(std::string_view text) {
    if (text.empty() || !is_ident_start(text.front())) {
        return false;
    }
    return std::ranges::all_of(text, is_ident_char);
}

bool is_dotted_identifier(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    std::size_t start = 0;
    while (true) {
        const std::size_t dot = text.find('.', start);
        const std::string_view segment = text.substr(
            start, dot == std::string_view::npos ? std::string_view::npos : dot - start);
        if (!is_identifier(segment)) {
            return false;
        }
        if (dot == std::string_view::npos) {
            return true;
        }
        start = dot + 1;
    }
}

bool is_control(unsigned char byte) {
    return byte < 0x20 || byte == 0x7f;
}

// Minimal re-implementation of the compiler spelling grammar for a class name: a qualified
// identifier with optional leading `::`, template arguments and trailing `const`/`*`/`&`. Bounded
// depth so a hostile spelling cannot exhaust the stack. (Kept local: linking the codegen CLI into
// the element library would invert the layering.)
bool is_cpp_type_spelling(std::string_view text) {
    if (text.empty() || text.size() > 512) {
        return false;
    }
    for (const char character : text) {
        const auto byte = static_cast<unsigned char>(character);
        if (is_control(byte) || character == '"' || character == '\\' || character == '#' ||
            character == ';' || character == '{' || character == '}') {
            return false;
        }
    }
    // Tokenize into identifiers and single-char punctuation, then check the shape
    // `ident (::ident)* (<...>,)* (const|*|&)*` allowing a leading `::` and `const`.
    std::size_t position = 0;
    const std::size_t size = text.size();
    auto skip_space = [&]() {
        while (position < size && (text[position] == ' ' || text[position] == '\t')) {
            ++position;
        }
    };
    auto keyword = [&](std::string_view word) {
        const std::size_t saved = position;
        skip_space();
        if (text.substr(position, word.size()) != word) {
            position = saved;
            return false;
        }
        position += word.size();
        if (position < size && is_ident_char(text[position])) {
            position = saved;
            return false;
        }
        return true;
    };
    auto identifier = [&]() {
        skip_space();
        if (position >= size || !is_ident_start(text[position])) {
            return false;
        }
        while (position < size && is_ident_char(text[position])) {
            ++position;
        }
        return true;
    };
    auto qualified = [&]() {
        skip_space();
        if (position + 1 < size && text[position] == ':' && text[position + 1] == ':') {
            position += 2;
        }
        if (!identifier()) {
            return false;
        }
        while (position + 1 < size && text[position] == ':' && text[position + 1] == ':') {
            position += 2;
            if (!identifier()) {
                return false;
            }
        }
        return true;
    };
    int depth = 0;
    auto type = [&]() -> bool {
        (void)keyword("const");
        if (!qualified()) {
            return false;
        }
        skip_space();
        if (position < size && text[position] == '<') {
            ++position;
            ++depth;
            if (depth > 16) {
                return false;
            }
            // One or more comma-separated types; recursion via a forward-declared lambda is
            // awkward, so template arguments are limited to one level of nesting here - the
            // manifest `cppClass` in practice is a plain qualified name.
            bool ok = false;
            while (position < size) {
                (void)keyword("const");
                if (!qualified()) {
                    break;
                }
                ok = true;
                skip_space();
                if (position < size && text[position] == ',') {
                    ++position;
                    continue;
                }
                break;
            }
            if (!ok) {
                return false;
            }
            skip_space();
            if (position >= size || text[position] != '>') {
                return false;
            }
            ++position;
            --depth;
        }
        while (true) {
            const std::size_t before = position;
            skip_space();
            if (position < size && (text[position] == '*' || text[position] == '&')) {
                ++position;
                continue;
            }
            if (keyword("const")) {
                continue;
            }
            position = before;
            break;
        }
        return true;
    };
    if (!type()) {
        return false;
    }
    skip_space();
    return position == size;
}

bool is_include_path(std::string_view path) {
    if (path.empty() || path.size() > 512) {
        return false;
    }
    if (path.front() == '/' || path.front() == '\\') {
        return false;
    }
    if (path.size() > 1 && path[1] == ':') {
        return false;
    }
    std::size_t start = 0;
    while (true) {
        const std::size_t slash = path.find('/', start);
        const std::string_view segment = path.substr(
            start, slash == std::string_view::npos ? std::string_view::npos : slash - start);
        if (segment.empty() || segment == "." || segment == "..") {
            return false;
        }
        for (const char character : segment) {
            const auto byte = static_cast<unsigned char>(character);
            if (is_control(byte) || character == '"' || character == '\\' || character == '\'' ||
                character == '#' || character == ';' || character == '{' || character == '}') {
                return false;
            }
        }
        if (slash == std::string_view::npos) {
            return true;
        }
        start = slash + 1;
    }
}

ui::boundary::Error fail(std::string code, std::string message) {
    ui::boundary::Error error;
    error.code = std::move(code);
    error.message = std::move(message);
    error.kind = ui::boundary::ErrorClass::Recoverable;
    return error;
}

std::expected<void, ui::boundary::Error> fail_with(std::string code, std::string message) {
    return std::unexpected(fail(std::move(code), std::move(message)));
}

bool is_resource_kind(PropType kind) {
    return kind == PropType::Texture || kind == PropType::Buffer || kind == PropType::Node;
}

bool is_payload_scalar(PropType kind) {
    switch (kind) {
    case PropType::Bool:
    case PropType::Int:
    case PropType::Float:
    case PropType::String:
    case PropType::Vec2:
    case PropType::Vec3:
    case PropType::Vec4:
    case PropType::Color:
        return true;
    case PropType::Mat4:
    case PropType::Texture:
    case PropType::Buffer:
    case PropType::Node:
        return false;
    }
    return false;
}

std::string named(const ElementManifest& manifest) {
    return "element `" + manifest.id + "`";
}

} // namespace

std::string_view input_kind_name(InputKind kind) {
    switch (kind) {
    case InputKind::Pointer:
        return "pointer";
    case InputKind::Wheel:
        return "wheel";
    case InputKind::Key:
        return "key";
    case InputKind::Text:
        return "text";
    case InputKind::Gamepad:
        return "gamepad";
    case InputKind::Pinch:
        return "pinch";
    case InputKind::Rotate:
        return "rotate";
    }
    return {};
}

std::optional<InputKind> input_kind_from_name(std::string_view name) {
    if (name == "pointer") {
        return InputKind::Pointer;
    }
    if (name == "wheel") {
        return InputKind::Wheel;
    }
    if (name == "key") {
        return InputKind::Key;
    }
    if (name == "text") {
        return InputKind::Text;
    }
    if (name == "gamepad") {
        return InputKind::Gamepad;
    }
    if (name == "pinch") {
        return InputKind::Pinch;
    }
    if (name == "rotate") {
        return InputKind::Rotate;
    }
    return std::nullopt;
}

const PropSchema* ElementManifest::find_prop(std::string_view name) const {
    for (const PropSchema& prop : props) {
        if (prop.name == name) {
            return &prop;
        }
    }
    return nullptr;
}

const EventSchema* ElementManifest::find_event(std::string_view name) const {
    for (const EventSchema& event : events) {
        if (event.name == name) {
            return &event;
        }
    }
    return nullptr;
}

bool ElementManifest::wants_input(InputKind kind) const {
    return std::ranges::find(input, kind) != input.end();
}

std::expected<void, ui::boundary::Error> validate_manifest(const ElementManifest& manifest) {
    constexpr std::string_view kSyntax = "TESSERA_ELEMENT_MANIFEST_SYNTAX";
    if (!is_dotted_identifier(manifest.id)) {
        return fail_with(std::string(kSyntax),
                         "element `id` must be a dotted identifier, not `" + manifest.id + "`");
    }
    const std::string who = named(manifest);
    if (!is_cpp_type_spelling(manifest.cpp_class)) {
        return fail_with(std::string(kSyntax),
                         who + ": `cppClass` must be a qualified C++ class spelling, not `" +
                             manifest.cpp_class + "`");
    }
    if (!is_include_path(manifest.source)) {
        return fail_with(std::string(kSyntax),
                         who +
                             ": `source` must be a project-relative path inside `ui/` with no "
                             "`..`, `\"` or newline, not `" +
                             manifest.source + "`");
    }
    if (!manifest.source.starts_with("ui/")) {
        return fail_with(std::string(kSyntax),
                         who + ": `source` must be inside `ui/`, not `" + manifest.source + "`");
    }
    for (std::size_t index = 0; index < manifest.props.size(); ++index) {
        const PropSchema& prop = manifest.props[index];
        if (!is_identifier(prop.name)) {
            return fail_with("TESSERA_ELEMENT_MANIFEST_TYPE",
                             who + ": prop name `" + prop.name + "` must be an identifier");
        }
        for (std::size_t prior = 0; prior < index; ++prior) {
            if (manifest.props[prior].name == prop.name) {
                return fail_with("TESSERA_ELEMENT_MANIFEST_DUPLICATE",
                                 who + ": prop `" + prop.name + "` is declared twice");
            }
        }
        if (prop.default_value) {
            const PropertyValue& value = *prop.default_value;
            if (is_resource_kind(prop.type)) {
                const auto id = value.as_resource();
                if (!id || *id == 0) {
                    return fail_with("TESSERA_ELEMENT_MANIFEST_TYPE",
                                     who + ": prop `" + prop.name +
                                         "` is a resource and its default must be a nonzero id");
                }
            } else if (value.kind() != prop.type) {
                return fail_with("TESSERA_ELEMENT_MANIFEST_TYPE",
                                 who + ": prop `" + prop.name + "` default has type `" +
                                     std::string(prop_type_name(value.kind())) + "`, expected `" +
                                     std::string(prop_type_name(prop.type)) + "`");
            }
        }
        if (prop.min_value && prop.max_value && *prop.min_value > *prop.max_value) {
            return fail_with("TESSERA_ELEMENT_MANIFEST_TYPE",
                             who + ": prop `" + prop.name + "` has min greater than max");
        }
        if (prop.default_value && (prop.type == PropType::Float || prop.type == PropType::Int)) {
            const double numeric =
                prop.type == PropType::Float
                    ? prop.default_value->as_float().value_or(0.0)
                    : static_cast<double>(prop.default_value->as_int().value_or(0));
            if ((prop.min_value && numeric < *prop.min_value) ||
                (prop.max_value && numeric > *prop.max_value)) {
                return fail_with("TESSERA_ELEMENT_MANIFEST_TYPE",
                                 who + ": prop `" + prop.name + "` default is out of bounds");
            }
        }
    }
    for (std::size_t index = 0; index < manifest.events.size(); ++index) {
        const EventSchema& event = manifest.events[index];
        if (!is_identifier(event.name)) {
            return fail_with("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                             who + ": event name `" + event.name + "` must be an identifier");
        }
        for (std::size_t prior = 0; prior < index; ++prior) {
            if (manifest.events[prior].name == event.name) {
                return fail_with("TESSERA_ELEMENT_MANIFEST_DUPLICATE",
                                 who + ": event `" + event.name + "` is declared twice");
            }
        }
        for (const PayloadField& field : event.payload) {
            if (!is_identifier(field.name) || !is_payload_scalar(field.type)) {
                return fail_with("TESSERA_ELEMENT_MANIFEST_TYPE",
                                 who + ": event `" + event.name + "` payload field `" + field.name +
                                     "` needs an identifier and a scalar/vector type");
            }
        }
    }
    for (const InputKind kind : manifest.input) {
        if (input_kind_name(kind).empty()) {
            return fail_with("TESSERA_ELEMENT_MANIFEST_TYPE", who + ": unknown input kind");
        }
    }
    if (manifest.shaders.empty()) {
        return fail_with(std::string(kSyntax), who + ": `shaders` must name at least one shader");
    }
    for (const std::string& shader : manifest.shaders) {
        // A framework shader id is a bare identifier (`batched2d`); an add-on shader id is
        // reverse-DNS (`acme.uvgradient`, issue #1137). The compiler resolves the dotted form
        // against the add-on table; the runtime only re-checks the safe grammar.
        if (!is_dotted_identifier(shader)) {
            return fail_with(std::string(kSyntax),
                             who + ": shader name `" + shader +
                                 "` must be an identifier or a reverse-DNS id");
        }
    }
    if (std::ranges::find(manifest.shaders, manifest.pipeline_shader) == manifest.shaders.end()) {
        return fail_with(std::string(kSyntax), who + ": pipeline shader `" +
                                                   manifest.pipeline_shader +
                                                   "` must be listed in `shaders`");
    }
    if (!is_identifier(manifest.pipeline_topology)) {
        return fail_with(std::string(kSyntax), who + ": pipeline topology `" +
                                                   manifest.pipeline_topology +
                                                   "` must be an identifier");
    }
    // Slice 5 render-field validation (spec sections 3, 12): the offscreen renderer only
    // implements the subset below; anything else refuses by name at registration, so the node
    // hosts nothing (the slice-2 contract). `composition` is `offscreen` only (`inline` is a
    // later slice — spec §7.1 pointer in the message). Formats and sample counts name exactly
    // the RHI-supported set; `depthFormat` empty means no depth attachment.
    if (manifest.composition != RenderComposition::Offscreen) {
        return fail_with("TESSERA_ELEMENT_MANIFEST_TYPE",
                         who + ": `render.composition` must be `offscreen` (`inline` is not "
                               "implemented yet — spec section 7.1)");
    }
    if (manifest.samples != 1 && manifest.samples != 4) {
        return fail_with(std::string(kSyntax), who + ": `render.samples` must be 1 or 4, not `" +
                                                   std::to_string(manifest.samples) + "`");
    }
    if (manifest.color_format != "rgba8_unorm") {
        return fail_with("TESSERA_ELEMENT_MANIFEST_TYPE", who + ": `render.colorFormat` must be " +
                                                              "`rgba8_unorm`, not `" +
                                                              manifest.color_format + "`");
    }
    if (!manifest.depth_format.empty() && manifest.depth_format != "d32_float") {
        return fail_with("TESSERA_ELEMENT_MANIFEST_TYPE", who + ": `render.depthFormat` must be " +
                                                              "empty or `d32_float`, not `" +
                                                              manifest.depth_format + "`");
    }
    if (manifest.max_pixel_width == 0 || manifest.max_pixel_height == 0) {
        return fail_with(std::string(kSyntax),
                         who + ": `render.maxPixelSize` must be positive in both axes");
    }
    if (manifest.color_format.empty()) {
        return fail_with(std::string(kSyntax), who + ": `render.colorFormat` is required");
    }
    if (!manifest.depth_format.empty() && !is_identifier(manifest.depth_format)) {
        return fail_with(std::string(kSyntax), who + ": `render.depthFormat` `" +
                                                   manifest.depth_format +
                                                   "` must be an identifier");
    }
    return {};
}

} // namespace tessera::element
