// SPDX-License-Identifier: MIT

// The record-typed `set` action: per-field compare and dirty-bit raise (ADR-056 decision 1, #834),
// split out of `emit_expr_actions.cpp` at its size budget.

#include "binding_reads.hpp"
#include "codegen_internal.hpp"
#include "emit_dirty.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

// A `set` of a record-typed state cell: compare field by field, raise the bits of the fields that
// changed, then assign. `value` is the C++ text of an expression of exactly this record type.
//
//   Form tessera_next = <value>;
//   if (!(state_form_.name == tessera_next.name)) { dirty_.set(kBit_state_form_name_); }
//   ... (one guarded set per member)
//   state_form_ = std::move(tessera_next);
//
// A `recordUpdate` writes exactly the fields it lists, so only those are compared: an unwritten
// field is copied from the current value and can never differ, and emitting its compare would be
// dead code (issue #834). A whole-record `set` passes `written` empty and compares every field. A
// NaN field always compares unequal, the safe direction (ADR-041 decision 6).
void emit_record_set(std::string_view cell_id, const ir::RecordType& record,
                     std::span<const ir::RecordType> records, const std::string& value,
                     std::span<const ir::RecordField> written, std::string& body) {
    const std::string member = member_name(cell_id);
    const std::vector<std::string> bits = cell_bit_ids(cell_id, record.name, records);
    body += "{\n";
    body += "const " + record.name + " tessera_next = " + value + ";\n";
    for (const ir::RecordMember& field : record.members) {
        if (!written.empty()) {
            bool is_written = false;
            for (const ir::RecordField& w : written) {
                if (w.name == field.name) {
                    is_written = true;
                    break;
                }
            }
            if (!is_written) {
                continue;
            }
        }
        body += "if (!(" + member + "." + field.name + " == tessera_next." + field.name + ")) {\n";
        // Raise only the leaf bits below this member (a member is a leaf itself when it is not a
        // plain record; a record member expands to its leaves).
        const std::string prefix = std::string(cell_id) + "." + field.name;
        for (const std::string& bit : bits) {
            if (bit == prefix || bit.rfind(prefix + ".", 0) == 0) {
                body += "dirty_.set(" + dirty_bit_name(bit) + ");\n";
            }
        }
        body += "}\n";
    }
    body += member + " = std::move(tessera_next);\n";
    body += "}\n";
}

} // namespace tessera::compiler::codegen::internal
