// SPDX-License-Identifier: MIT

// Reads of nullable values: the access through a narrowed optional (`ir::Expr::present`, set by the
// lowering's narrowing pass) and the checks that keep an unproven read a named error.

#include "core/emit_common.hpp"
#include "emit_expr.hpp"
#include "value_ops.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {
namespace {

constexpr std::string_view kOptional = "optional<";

std::string_view unwrap(std::string_view type) {
    if (type.starts_with(kOptional) && type.ends_with('>')) {
        return type.substr(kOptional.size(), type.size() - kOptional.size() - 1);
    }
    return type;
}

const ir::RecordMember* find_member(std::span<const ir::RecordType> records,
                                    std::string_view record, std::string_view name) {
    for (const ir::RecordType& type : records) {
        if (type.name != record) {
            continue;
        }
        for (const ir::RecordMember& member : type.members) {
            if (member.name == name) {
                return &member;
            }
        }
    }
    return nullptr;
}

} // namespace

std::string present_path(std::string_view base, std::string_view fields, std::uint32_t present) {
    std::string out(base);
    std::uint32_t bit = 1;
    while (true) {
        if ((present & bit) != 0) {
            out = "tessera::ui::present(" + out + ")";
        }
        if (fields.empty()) {
            return out;
        }
        const std::size_t next = fields.find('.', 1);
        out += fields.substr(0, next);
        fields = next == std::string_view::npos ? std::string_view{} : fields.substr(next);
        bit <<= 1U;
    }
}

bool leaf_present(const ir::Expr& expr) {
    if (expr.kind != ir::ExprKind::Ref || expr.present == 0) {
        return false;
    }
    std::uint32_t bit = 1;
    for (const char c : expr.id) {
        bit = c == '.' ? bit << 1U : bit;
    }
    return (expr.present & bit) != 0;
}

bool member_needs_guard(std::string_view base_type, std::string_view fields, std::uint32_t present,
                        std::span<const ir::RecordType> records) {
    // `fields` is `.a.b`: every member that is read through (not the last) must be proven when it
    // is optional.
    std::string_view type = unwrap(base_type);
    std::uint32_t bit = 2;
    while (!fields.empty()) {
        const std::size_t next = fields.find('.', 1);
        const ir::RecordMember* member = find_member(
            records, type,
            fields.substr(1, next == std::string_view::npos ? std::string_view::npos : next - 1));
        if (member == nullptr || next == std::string_view::npos) {
            return false;
        }
        const bool optional = member->optional || member->type.starts_with(kOptional);
        if (optional && (present & bit) == 0) {
            return true;
        }
        type = unwrap(member->type);
        fields = fields.substr(next);
        bit <<= 1U;
    }
    return false;
}

} // namespace tessera::compiler::codegen::internal
