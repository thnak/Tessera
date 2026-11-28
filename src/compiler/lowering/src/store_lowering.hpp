// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/store.hpp"
#include "tessera/compiler/ir/types.hpp"
#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"

#include <optional>
#include <span>
#include <vector>

// Internal seam of the zustand store lowering (issue #1102): `Module::stores` of every project file
// become `ir::Store` entries. Not installed.
namespace tessera::compiler::lowering::internal {

// Lowers the stores declared in `sources`, appending to `out` sorted by name. `records` is the
// project's record type table. Stops at the first error and returns it with the file its span is
// measured in already set.
[[nodiscard]] std::optional<jsx::Diagnostic> lower_stores(std::span<const ModuleSource> sources,
                                                          std::span<const ir::RecordType> records,
                                                          std::vector<ir::Store>& out);

} // namespace tessera::compiler::lowering::internal
