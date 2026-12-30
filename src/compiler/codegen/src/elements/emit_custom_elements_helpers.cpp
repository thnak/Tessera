// SPDX-License-Identifier: MIT

// Includes and detail helpers of generated `<CustomElement>` bindings (issue #1432). Split from
// emit_custom_elements.cpp at the 500-line hard limit.

#include "emit_custom_elements.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

std::optional<std::array<float, 4>> parse_hex_color(std::string_view text) {
    if (text.empty() || text.front() != '#') {
        return std::nullopt;
    }
    text.remove_prefix(1);
    const auto nibble = [](char raw) -> int {
        if (raw >= '0' && raw <= '9') {
            return raw - '0';
        }
        if (raw >= 'a' && raw <= 'f') {
            return raw - 'a' + 10;
        }
        if (raw >= 'A' && raw <= 'F') {
            return raw - 'A' + 10;
        }
        return -1;
    };
    std::array<int, 4> channels{0, 0, 0, 0};
    if (text.size() == 3 || text.size() == 4) {
        for (std::size_t i = 0; i < text.size(); ++i) {
            const int value = nibble(text[i]);
            if (value < 0) {
                return std::nullopt;
            }
            channels[i] = value * 17;
        }
        if (text.size() == 3) {
            channels[3] = 255;
        }
    } else if (text.size() == 6 || text.size() == 8) {
        const std::size_t count = text.size() / 2;
        for (std::size_t i = 0; i < count; ++i) {
            const int high = nibble(text[i * 2]);
            const int low = nibble(text[i * 2 + 1]);
            if (high < 0 || low < 0) {
                return std::nullopt;
            }
            channels[i] = high * 16 + low;
        }
        if (count == 3) {
            channels[3] = 255;
        }
    } else {
        return std::nullopt;
    }
    constexpr float kScale = 1.0f / 255.0f;
    return std::array<float, 4>{
        static_cast<float>(channels[0]) * kScale, static_cast<float>(channels[1]) * kScale,
        static_cast<float>(channels[2]) * kScale, static_cast<float>(channels[3]) * kScale};
}

void include_once(CppWriter& writer, std::string_view line) {
    if (writer.text.find(std::string(line) + "\n") == std::string::npos) {
        writer.line(line);
    }
}

void emit_event_kind_helper(CppWriter& writer) {
    writer.line("[[maybe_unused]] std::string_view tessera_element_event_kind("
                "tessera::ui::InputEventType type) {");
    ++writer.indent;
    writer.line("switch (type) {");
    ++writer.indent;
    constexpr std::pair<const char*, const char*> kKinds[] = {
        {"PointerMove", "pointerMove"},
        {"PointerDown", "pointerDown"},
        {"PointerUp", "pointerUp"},
        {"PointerCancel", "pointerCancel"},
        {"Wheel", "wheel"},
        {"KeyDown", "keyDown"},
        {"KeyUp", "keyUp"},
        {"Text", "text"},
        {"CompositionStart", "compositionStart"},
        {"CompositionUpdate", "compositionUpdate"},
        {"CompositionEnd", "compositionEnd"},
        {"Focus", "focus"},
        {"Blur", "blur"},
        {"EditText", "editText"},
        {"BackRequested", "backRequested"},
        {"VolumeKey", "volumeKey"},
        {"DeleteSurrounding", "deleteSurrounding"},
        {"FileDragMove", "fileDragMove"},
        {"FileDragLeave", "fileDragLeave"},
        {"FileDrop", "fileDrop"},
    };
    for (const auto& [name, text] : kKinds) {
        writer.line("case tessera::ui::InputEventType::" + std::string(name) + ": return \"" +
                    text + "\";");
    }
    --writer.indent;
    writer.line("}");
    writer.line("return \"pointerMove\";");
    --writer.indent;
    writer.line("}");
}

void emit_event_text_helper(CppWriter& writer) {
    writer.line("[[maybe_unused]] std::string tessera_element_event_text("
                "const tessera::element::ElementEvent& event) {");
    ++writer.indent;
    writer.line("const std::size_t count = event.event.text_size <= "
                "tessera::ui::kMaxEditTextBytes ? event.event.text_size : "
                "tessera::ui::kMaxEditTextBytes;");
    writer.line("if (count > 0) {");
    ++writer.indent;
    writer.line("return std::string(event.event.text.data(), count);");
    --writer.indent;
    writer.line("}");
    writer.line("std::uint32_t code = event.event.text_codepoint;");
    writer.line("if (code == 0) {");
    ++writer.indent;
    writer.line("return {};");
    --writer.indent;
    writer.line("}");
    writer.line("std::string out;");
    writer.line("if (code < 0x80) {");
    ++writer.indent;
    writer.line("out.push_back(static_cast<char>(code));");
    --writer.indent;
    writer.line("} else if (code < 0x800) {");
    ++writer.indent;
    writer.line("out.push_back(static_cast<char>(0xC0 | (code >> 6)));");
    writer.line("out.push_back(static_cast<char>(0x80 | (code & 0x3F)));");
    --writer.indent;
    writer.line("} else if (code < 0x10000) {");
    ++writer.indent;
    writer.line("out.push_back(static_cast<char>(0xE0 | (code >> 12)));");
    writer.line("out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));");
    writer.line("out.push_back(static_cast<char>(0x80 | (code & 0x3F)));");
    --writer.indent;
    writer.line("} else {");
    ++writer.indent;
    writer.line("out.push_back(static_cast<char>(0xF0 | (code >> 18)));");
    writer.line("out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));");
    writer.line("out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));");
    writer.line("out.push_back(static_cast<char>(0x80 | (code & 0x3F)));");
    --writer.indent;
    writer.line("}");
    writer.line("return out;");
    --writer.indent;
    writer.line("}");
}

void emit_color_helper(CppWriter& writer) {
    writer.line("[[maybe_unused]] tessera::element::Vec4Value tessera_element_color("
                "std::string_view text) {");
    ++writer.indent;
    writer.line("if (!text.empty() && text.front() == '#') {");
    ++writer.indent;
    writer.line("text.remove_prefix(1);");
    --writer.indent;
    writer.line("}");
    writer.line("const auto nibble = [](char raw) -> int {");
    ++writer.indent;
    writer.line("if (raw >= '0' && raw <= '9') { return raw - '0'; }");
    writer.line("if (raw >= 'a' && raw <= 'f') { return raw - 'a' + 10; }");
    writer.line("if (raw >= 'A' && raw <= 'F') { return raw - 'A' + 10; }");
    writer.line("return -1;");
    --writer.indent;
    writer.line("};");
    writer.line("int channels[4] = {0, 0, 0, 255};");
    writer.line("const std::size_t digits = text.size();");
    writer.line("if (digits == 3 || digits == 4) {");
    ++writer.indent;
    writer.line("for (std::size_t i = 0; i < digits; ++i) {");
    ++writer.indent;
    writer.line("const int value = nibble(text[i]);");
    writer.line("if (value < 0) { return {}; }");
    writer.line("channels[i] = value * 17;");
    --writer.indent;
    writer.line("}");
    --writer.indent;
    writer.line("} else if (digits == 6 || digits == 8) {");
    ++writer.indent;
    writer.line("for (std::size_t i = 0; i < digits / 2; ++i) {");
    ++writer.indent;
    writer.line("const int high = nibble(text[i * 2]);");
    writer.line("const int low = nibble(text[i * 2 + 1]);");
    writer.line("if (high < 0 || low < 0) { return {}; }");
    writer.line("channels[i] = high * 16 + low;");
    --writer.indent;
    writer.line("}");
    --writer.indent;
    writer.line("} else {");
    ++writer.indent;
    writer.line("return {};");
    --writer.indent;
    writer.line("}");
    writer.line("return tessera::element::Vec4Value{static_cast<float>(channels[0]) / 255.0f, "
                "static_cast<float>(channels[1]) / 255.0f, "
                "static_cast<float>(channels[2]) / 255.0f, "
                "static_cast<float>(channels[3]) / 255.0f};");
    --writer.indent;
    writer.line("}");
}

} // namespace

std::optional<std::array<float, 4>> custom_element_color_literal(const ir::Expr& expr) {
    if (expr.kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    const auto* text = std::get_if<std::string>(&expr.literal);
    return text != nullptr ? parse_hex_color(*text) : std::nullopt;
}

void emit_custom_element_includes(CppWriter& writer, const std::vector<CustomElementSite>& sites) {
    if (sites.empty()) {
        return;
    }
    include_once(writer, "#include \"tessera/element/scene/element_scene_host.hpp\"");
    include_once(writer, "#include <array>");
    include_once(writer, "#include <cstddef>");
    include_once(writer, "#include <cstdint>");
    include_once(writer, "#include <span>");
    include_once(writer, "#include <string>");
    include_once(writer, "#include <string_view>");
    include_once(writer, "#include <utility>");
}

void emit_custom_element_helpers(CppWriter& writer, const std::vector<CustomElementSite>& sites) {
    if (sites.empty()) {
        return;
    }
    writer.open("namespace");
    emit_event_kind_helper(writer);
    emit_event_text_helper(writer);
    emit_color_helper(writer);
    writer.close("");
    writer.line("");
}

} // namespace tessera::compiler::codegen::internal
