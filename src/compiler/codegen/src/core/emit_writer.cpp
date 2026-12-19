// SPDX-License-Identifier: MIT

#include "codegen_internal.hpp"

namespace tessera::compiler::codegen::internal {

void CppWriter::line(std::string_view line_text) {
    text.append(static_cast<std::size_t>(indent) * 2, ' ');
    text += line_text;
    text += '\n';
}

void CppWriter::open(std::string_view header_text) {
    std::string header(header_text);
    header += " {";
    line(header);
    ++indent;
}

void CppWriter::close(std::string_view suffix) {
    --indent;
    std::string closing("}");
    closing += suffix;
    line(closing);
}

} // namespace tessera::compiler::codegen::internal
