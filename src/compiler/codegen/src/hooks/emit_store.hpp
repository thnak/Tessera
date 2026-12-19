// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "tessera/compiler/codegen/codegen.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {

// The file name of a store's generated service header. Flat, like every generated file: the rules
// name it as the `header` of the derived service (`rules/store_service.hpp`), so a component that
// requires the store includes exactly this.
[[nodiscard]] std::string store_header_name(const ir::Store& store);

// Emits `tessera::store::<Name>` (docs/specs/store-i18n-shims-v1.md, issue #1102): an
// `Observable<State>` seeded with the store's initial record, the `state()` accessor the service
// manifest names, and one void method per action that applies its `set` partials. False with
// `error` set when an expression has no C++ form.
[[nodiscard]] bool emit_store_header(const ir::IrModule& module, const ir::Store& store,
                                     GeneratedFile& file, std::string& error);

} // namespace tessera::compiler::codegen::internal
