// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

// Appends the readable fields of one payload record parameter (`append_payload_record_locals`
// lives in emit_payload_fields.cpp, split out to keep this table under the file-size target).
void append_payload_record_locals(std::string_view record, std::string_view name,
                                  LocalBindings& locals);

} // namespace tessera::compiler::codegen::internal
