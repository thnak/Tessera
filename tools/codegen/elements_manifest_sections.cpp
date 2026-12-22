// SPDX-License-Identifier: MIT

// The non-prop sections of the custom-element manifest reader (slice 6, spec section 3): input,
// focusable, semantics, shaders, pipeline, render, test and platforms. Split from
// elements_manifest_props.cpp at the file-size limit; see elements_manifest_internal.hpp.

#include "elements_manifest_internal.hpp"
#include "tessera/compiler/spelling.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace json = tessera::harness;

constexpr std::array<std::string_view, 7> kInputKinds = {"pointer", "wheel", "key",   "text",
                                                         "gamepad", "pinch", "rotate"};
constexpr std::size_t kMaxInputs = 7;
constexpr std::size_t kMaxShaders = 64;
constexpr std::size_t kMaxPlatforms = 16;

} // namespace

std::expected<void, ElementsError> read_semantics(const json::JsonValue& node, ElementEntry& entry,
                                                  const std::string& where) {
    if (!node.is_object()) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + ": `semantics` must be an object"));
    }
    if (std::optional<ElementsError> unknown =
            reject_unknown(node, {"role", "name", "value", "description"}, where + " semantics")) {
        return std::unexpected(std::move(*unknown));
    }
    const auto read = [&](std::string_view key,
                          std::string& out) -> std::expected<void, ElementsError> {
        auto text = optional_string(node, key, where + " semantics");
        if (!text) {
            return std::unexpected(text.error());
        }
        out = std::move(*text);
        return {};
    };
    if (auto value = read("role", entry.semantics_role); !value) {
        return std::unexpected(value.error());
    }
    if (auto value = read("name", entry.semantics_name); !value) {
        return std::unexpected(value.error());
    }
    if (auto value = read("value", entry.semantics_value); !value) {
        return std::unexpected(value.error());
    }
    if (auto value = read("description", entry.semantics_description); !value) {
        return std::unexpected(value.error());
    }
    return {};
}

std::expected<void, ElementsError> read_input(const json::JsonValue& node, ElementEntry& entry,
                                              const std::string& where) {
    if (!node.is_array()) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + ": `input` must be an array"));
    }
    if (node.size() > kMaxInputs) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + ": `input` has too many entries"));
    }
    for (const json::JsonValue& item : *node.as_array()) {
        const std::optional<std::string_view> text = item.as_string();
        if (!text || std::ranges::find(kInputKinds, *text) == kInputKinds.end()) {
            return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                                        where + ": an `input` entry must be pointer, wheel, key, "
                                                "text, gamepad, pinch or rotate"));
        }
        if (std::ranges::find(entry.input, *text) != entry.input.end()) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_MANIFEST_DUPLICATE",
                     where + ": input `" + std::string(*text) + "` is declared twice"));
        }
        entry.input.emplace_back(*text);
    }
    return {};
}

std::expected<void, ElementsError> read_pipeline(const json::JsonValue& node, ElementEntry& entry,
                                                 const std::string& where) {
    if (!node.is_object()) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + ": `pipeline` must be an object"));
    }
    if (std::optional<ElementsError> unknown = reject_unknown(
            node,
            {"shader", "topology", "depthTest", "depthWrite", "depthCompare", "cull", "blend"},
            where + " pipeline")) {
        return std::unexpected(std::move(*unknown));
    }
    auto shader = required_string(node, "shader", where + " pipeline");
    if (!shader) {
        return std::unexpected(shader.error());
    }
    entry.pipeline_shader = std::move(*shader);
    auto read_text = [&](std::string_view key, std::string& out,
                         std::string_view fallback) -> std::expected<void, ElementsError> {
        if (node.find(key) == nullptr) {
            out = std::string(fallback);
            return {};
        }
        auto text = optional_string(node, key, where + " pipeline");
        if (!text) {
            return std::unexpected(text.error());
        }
        if (text->empty()) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                     where + " pipeline: `" + std::string(key) + "` must be a non-empty string"));
        }
        out = std::move(*text);
        return {};
    };
    if (auto value = read_text("topology", entry.pipeline_topology, "triangle_list"); !value) {
        return std::unexpected(value.error());
    }
    if (auto value = read_text("depthCompare", entry.pipeline_depth_compare, ""); !value) {
        return std::unexpected(value.error());
    }
    if (auto value = read_text("cull", entry.pipeline_cull, ""); !value) {
        return std::unexpected(value.error());
    }
    if (auto value = read_text("blend", entry.pipeline_blend, ""); !value) {
        return std::unexpected(value.error());
    }
    auto depth_test = optional_bool(node, "depthTest", where + " pipeline", false);
    auto depth_write = optional_bool(node, "depthWrite", where + " pipeline", false);
    if (!depth_test || !depth_write) {
        return std::unexpected(!depth_test ? depth_test.error() : depth_write.error());
    }
    entry.pipeline_depth_test = *depth_test;
    entry.pipeline_depth_write = *depth_write;
    if (std::ranges::find(entry.shaders, entry.pipeline_shader) == entry.shaders.end()) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    where + ": pipeline shader `" + entry.pipeline_shader +
                                        "` must be listed in `shaders`"));
    }
    return {};
}

std::expected<void, ElementsError> read_render(const json::JsonValue& node, ElementEntry& entry,
                                               const std::string& where) {
    if (!node.is_object()) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + ": `render` must be an object"));
    }
    if (std::optional<ElementsError> unknown = reject_unknown(
            node, {"composition", "mode", "colorFormat", "depthFormat", "samples", "maxPixelSize"},
            where + " render")) {
        return std::unexpected(std::move(*unknown));
    }
    auto composition = optional_string(node, "composition", where + " render");
    auto mode = optional_string(node, "mode", where + " render");
    auto color = optional_string(node, "colorFormat", where + " render");
    auto depth = optional_string(node, "depthFormat", where + " render");
    if (!composition || !mode || !color || !depth) {
        return std::unexpected(!composition ? composition.error()
                               : !mode      ? mode.error()
                               : !color     ? color.error()
                                            : depth.error());
    }
    entry.render_composition = composition->empty() ? "offscreen" : std::move(*composition);
    entry.render_mode = mode->empty() ? "onDemand" : std::move(*mode);
    entry.render_color_format = color->empty() ? "rgba8_unorm" : std::move(*color);
    entry.render_depth_format = std::move(*depth);
    if (entry.render_composition != "offscreen") {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                                    where + " render: `composition` must be `offscreen` (`inline` "
                                            "is not implemented yet — spec section 7.1)"));
    }
    if (entry.render_mode != "onDemand" && entry.render_mode != "continuous") {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                                    where + " render: `mode` must be `onDemand` or `continuous`"));
    }
    if (entry.render_color_format != "rgba8_unorm") {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                                    where + " render: `colorFormat` must be `rgba8_unorm`"));
    }
    if (!entry.render_depth_format.empty() && entry.render_depth_format != "d32_float") {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                                    where + " render: `depthFormat` must be empty or `d32_float`"));
    }
    if (const json::JsonValue* samples = node.find("samples")) {
        const std::optional<std::int64_t> count = samples->as_integer();
        if (!count || (*count != 1 && *count != 4)) {
            return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                        where + " render: `samples` must be 1 or 4"));
        }
        entry.render_samples = static_cast<std::uint32_t>(*count);
    }
    if (const json::JsonValue* size = node.find("maxPixelSize")) {
        if (!size->is_array() || size->as_array()->size() != 2) {
            return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                        where + " render: `maxPixelSize` must be [width, height]"));
        }
        const json::JsonValue::Array& dims = *size->as_array();
        const std::optional<std::int64_t> width = dims[0].as_integer();
        const std::optional<std::int64_t> height = dims[1].as_integer();
        constexpr std::int64_t kMaxDimension =
            static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max());
        if (!width || !height || *width <= 0 || *height <= 0 || *width > kMaxDimension ||
            *height > kMaxDimension) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                     where + " render: `maxPixelSize` must be positive integers"));
        }
        entry.render_max_pixel_width = static_cast<std::uint32_t>(*width);
        entry.render_max_pixel_height = static_cast<std::uint32_t>(*height);
    }
    return {};
}

std::expected<void, ElementsError> read_test(const json::JsonValue& node, ElementEntry& entry,
                                             const std::string& where) {
    if (!node.is_object()) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + ": `test` must be an object"));
    }
    if (std::optional<ElementsError> unknown =
            reject_unknown(node, {"unit", "headless", "snapshot"}, where + " test")) {
        return std::unexpected(std::move(*unknown));
    }
    auto unit = optional_bool(node, "unit", where + " test", false);
    auto snapshot = optional_bool(node, "snapshot", where + " test", false);
    if (!unit || !snapshot) {
        return std::unexpected(!unit ? unit.error() : snapshot.error());
    }
    entry.test_unit = *unit;
    entry.test_snapshot = *snapshot;
    if (const json::JsonValue* headless = node.find("headless")) {
        if (!headless->is_array()) {
            return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                        where + " test: `headless` must be an array"));
        }
        for (const json::JsonValue& item : *headless->as_array()) {
            const std::optional<std::string_view> text = item.as_string();
            if (!text || (*text != "structural" && *text != "golden")) {
                return std::unexpected(
                    fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                         where + " test: a `headless` entry must be `structural` or `golden`"));
            }
            if (*text == "structural") {
                entry.test_structural = true;
            } else {
                entry.test_golden = true;
            }
        }
    }
    return {};
}

std::expected<void, ElementsError> read_platforms(const json::JsonValue& node, ElementEntry& entry,
                                                  const std::string& where) {
    if (!node.is_array() || node.size() > kMaxPlatforms) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    where + ": `platforms` must be a bounded array"));
    }
    for (const json::JsonValue& item : *node.as_array()) {
        const std::optional<std::string_view> text = item.as_string();
        if (!text || !spelling::is_identifier(*text)) {
            return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                                        where + ": a platform must be an identifier"));
        }
        if (std::ranges::find(entry.platforms, *text) != entry.platforms.end()) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_MANIFEST_DUPLICATE",
                     where + ": platform `" + std::string(*text) + "` is declared twice"));
        }
        entry.platforms.emplace_back(*text);
    }
    return {};
}

std::expected<ElementEntry, ElementsError>
read_element_entry(const tessera::harness::JsonValue& node, const std::string& where) {
    if (!node.is_object()) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + " must be an object"));
    }
    if (std::optional<ElementsError> unknown =
            reject_unknown(node,
                           {"id", "cppClass", "source", "props", "events", "input", "focusable",
                            "semantics", "shaders", "pipeline", "render", "test", "platforms"},
                           where)) {
        return std::unexpected(std::move(*unknown));
    }
    ElementEntry entry;
    auto id = required_string(node, "id", where);
    auto cpp = required_string(node, "cppClass", where);
    auto source = required_string(node, "source", where);
    if (!id || !cpp || !source) {
        return std::unexpected(!id ? id.error() : !cpp ? cpp.error() : source.error());
    }
    entry.id = std::move(*id);
    entry.cpp_class = std::move(*cpp);
    entry.source = std::move(*source);
    // All three reach generated text: `id` becomes `elements.d.ts` (`ElementProps` keys and a
    // comment) and the generated registry keys, `cppClass` a C++ type and `source` a project path.
    // They are untrusted project input (docs/design/security.md section 4.1), so each is checked
    // against its grammar here (#1477).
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
    if (!entry.source.starts_with("ui/")) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                 named + ": `source` must be inside `ui/`, not `" + entry.source + "`"));
    }
    if (entry.source.size() > 512) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", named + ": `source` is too long"));
    }
    if (const json::JsonValue* props = node.find("props"); props != nullptr) {
        if (!props->is_array() || props->size() > 64) {
            return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                        named + ": `props` must be a bounded array"));
        }
        for (const json::JsonValue& prop : *props->as_array()) {
            auto parsed = read_prop(prop, named);
            if (!parsed) {
                return std::unexpected(parsed.error());
            }
            if (std::ranges::find(entry.props, parsed->name, &ElementProp::name) !=
                entry.props.end()) {
                return std::unexpected(
                    fail("TESSERA_ELEMENT_MANIFEST_DUPLICATE",
                         named + ": prop `" + parsed->name + "` is declared twice"));
            }
            entry.props.push_back(std::move(*parsed));
        }
    }
    if (const json::JsonValue* events = node.find("events"); events != nullptr) {
        if (!events->is_array() || events->size() > 64) {
            return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                        named + ": `events` must be a bounded array"));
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
    if (const json::JsonValue* input = node.find("input"); input != nullptr) {
        if (auto result = read_input(*input, entry, named); !result) {
            return std::unexpected(result.error());
        }
    }
    auto focusable = optional_bool(node, "focusable", named, false);
    if (!focusable) {
        return std::unexpected(focusable.error());
    }
    entry.focusable = *focusable;
    if (const json::JsonValue* semantics = node.find("semantics"); semantics != nullptr) {
        if (auto result = read_semantics(*semantics, entry, named); !result) {
            return std::unexpected(result.error());
        }
    }
    const json::JsonValue* shaders = node.find("shaders");
    if (shaders == nullptr || !shaders->is_array() || shaders->empty() ||
        shaders->size() > kMaxShaders) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    named + ": `shaders` must name at least one bounded shader"));
    }
    for (const json::JsonValue& shader : *shaders->as_array()) {
        const std::optional<std::string_view> text = shader.as_string();
        // A framework shader id is a bare identifier (`batched2d`); an add-on shader id is
        // reverse-DNS (`acme.uvgradient`). The driver resolves the dotted form against the add-on
        // shader table (issue #1137); the grammar here only keeps the text safe to emit.
        if (!text || !spelling::is_dotted_identifier(*text)) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                     named + ": a shader name must be an identifier or a reverse-DNS id"));
        }
        entry.shaders.emplace_back(*text);
    }
    const json::JsonValue* pipeline = node.find("pipeline");
    if (pipeline == nullptr) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", named + ": `pipeline` is required"));
    }
    if (auto result = read_pipeline(*pipeline, entry, named); !result) {
        return std::unexpected(result.error());
    }
    const json::JsonValue* render = node.find("render");
    if (render == nullptr) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", named + ": `render` is required"));
    }
    if (auto result = read_render(*render, entry, named); !result) {
        return std::unexpected(result.error());
    }
    if (const json::JsonValue* test = node.find("test"); test != nullptr) {
        if (auto result = read_test(*test, entry, named); !result) {
            return std::unexpected(result.error());
        }
    }
    if (const json::JsonValue* platforms = node.find("platforms"); platforms != nullptr) {
        if (auto result = read_platforms(*platforms, entry, named); !result) {
            return std::unexpected(result.error());
        }
    }
    return entry;
}

} // namespace tessera::compiler::codegen::cli::internal
