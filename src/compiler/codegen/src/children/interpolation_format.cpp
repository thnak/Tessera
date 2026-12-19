// SPDX-License-Identifier: MIT

// The per-file `format_value` helpers emitted into every generated component source (split out of
// `interpolation.cpp`, which owns the collection walks and the apply_state path).

#include "interpolation.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

void emit_format_helpers(CppWriter& writer) {
    writer.open("namespace");
    writer.line("[[maybe_unused]] std::string format_value(bool value) {");
    ++writer.indent;
    writer.line("return value ? \"true\" : \"false\";");
    --writer.indent;
    writer.line("}");
    writer.line("[[maybe_unused]] std::string format_value(int value) {");
    ++writer.indent;
    writer.line("return std::to_string(value);");
    --writer.indent;
    writer.line("}");
    writer.line("[[maybe_unused]] std::string format_value(std::int64_t value) {");
    ++writer.indent;
    writer.line("return std::to_string(value);");
    --writer.indent;
    writer.line("}");
    writer.line("[[maybe_unused]] std::string format_value(double value) {");
    ++writer.indent;
    writer.line("char buffer[32];");
    writer.line("const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);");
    writer.line("return std::string(buffer, result.ptr);");
    --writer.indent;
    writer.line("}");
    writer.line("[[maybe_unused]] std::string format_value(std::string_view value) {");
    ++writer.indent;
    writer.line("return std::string(value);");
    --writer.indent;
    writer.line("}");
    writer.line("[[maybe_unused]] std::string format_value(const std::string& value) {");
    ++writer.indent;
    writer.line("return value;");
    --writer.indent;
    writer.line("}");
    writer.line("[[maybe_unused]] std::string format_value(const char* value) {");
    ++writer.indent;
    writer.line("return std::string(value);");
    --writer.indent;
    writer.line("}");
    writer.close("");
    writer.line("");
}

} // namespace tessera::compiler::codegen::internal
