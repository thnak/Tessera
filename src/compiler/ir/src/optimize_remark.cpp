// SPDX-License-Identifier: MIT

#include "tessera/compiler/ir/optimize/remark.hpp"

#include <utility>

namespace tessera::compiler::ir::optimize {

std::string_view remark_kind_name(RemarkKind kind) {
    switch (kind) {
    case RemarkKind::Applied:
        return "applied";
    case RemarkKind::Missed:
        return "missed";
    case RemarkKind::Note:
        return "note";
    }
    return "note";
}

std::string format_remark(const Remark& remark) {
    std::string text;
    if (!remark.span.file.empty()) {
        text += remark.span.file + ":" + std::to_string(remark.span.line) + ":" +
                std::to_string(remark.span.column) + ": ";
    }
    text += "remark[" + remark.pass + "] " + std::string(remark_kind_name(remark.kind)) + ": " +
            remark.message;
    if (!remark.reason.empty()) {
        text += ": " + remark.reason;
    }
    if (!remark.code.empty()) {
        text += " [" + std::string(remark.code) + "]";
    }
    return text;
}

void RemarkSink::add(Remark remark) {
    remarks_.push_back(std::move(remark));
}

} // namespace tessera::compiler::ir::optimize
