// SPDX-License-Identifier: MIT

// ADR-154: the JSON codecs of the records a component persists (`useStorageJson`), emitted into
// `<module>_types.hpp` beside the structs; every rule is in `tessera/appfw/state_record_codec.hpp`.

#pragma once

#include "core/codegen_internal.hpp"

#include <vector>

namespace tessera::compiler::codegen::internal {

// The records a persisted state cell holds, directly or through members, lists and nullables, in
// the order of `order`.
[[nodiscard]] std::vector<const ir::RecordType*>
persisted_records(const ir::IrModule& module, const std::vector<const ir::RecordType*>& order);

// One `tessera_state_encode` and `tessera_state_decode` overload per record.
void emit_state_codecs(CppWriter& writer, const std::vector<const ir::RecordType*>& records);

} // namespace tessera::compiler::codegen::internal
