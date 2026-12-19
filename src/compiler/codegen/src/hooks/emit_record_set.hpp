// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <span>
#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

// A `set` of a record-typed state cell (`emit_record_set.cpp`): compare field by field, raise the
// dirty bits of the fields that changed, then assign. `written` limits the compare to the listed
// fields (a `recordUpdate`); empty compares every member. Appends C++ statements to `body`.
void emit_record_set(std::string_view cell_id, const ir::RecordType& record,
                     std::span<const ir::RecordType> records, const std::string& value,
                     std::span<const ir::RecordField> written, std::string& body);

} // namespace tessera::compiler::codegen::internal
