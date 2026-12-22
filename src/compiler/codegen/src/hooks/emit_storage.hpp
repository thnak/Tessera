// SPDX-License-Identifier: MIT

// ADR-110 (issue #1527): the C++ of a persisted state cell (`useStorage`, `useStorageJson`). A cell
// with a `persist_key` gets one `tessera::appfw::StorageSlot` member; `attach_services()` binds it
// to the `StateStorage` the component resolved (the implicit `svc::state_storage` requirement) and
// adopts a cached value at once, a load or another writer's change arrives through the slot's
// callback (mark the cell dirty, schedule an update), the `set` action writes through the slot, and
// `unmount()` unbinds. A component with no persisted cell emits not one byte of this.

#pragma once

#include "core/codegen_internal.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {

[[nodiscard]] bool uses_storage(const ir::Component& component);

// The `StorageSlot` members.
void emit_storage_fields(CppWriter& writer, const ir::Component& component);

// The lines `attach_services()` ends with.
[[nodiscard]] bool emit_storage_attach(CppWriter& writer, const ir::Component& component,
                                       std::string& error);

// The lines `unmount()` runs.
void emit_storage_unmount(CppWriter& writer, const ir::Component& component);

// True when mount()/unmount() have service work to do beyond instances and overlays: an
// observable subscription, a persisted state (emit_storage.cpp) or a view transition to cancel.
[[nodiscard]] bool uses_mount_services(const ir::Component& component);

// ADR-110: the statement that stores a persisted state after a `set` of `target`; empty otherwise.
[[nodiscard]] std::string storage_write_line(const ir::Component& component,
                                             const std::string& target);

} // namespace tessera::compiler::codegen::internal
