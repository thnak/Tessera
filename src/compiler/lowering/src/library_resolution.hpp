// SPDX-License-Identifier: MIT

// Bundled `tessera-ui` resolution for project lowering (split from module_lowering.cpp for the
// source-size limit): whether an import answers from the bundled registry, and the resolution
// itself. The preview walk (`tools/codegen/project_walk.hpp`) mirrors the staging condition
// here, so walk and lowering reach the same files.

#pragma once

#include "component_shadowing.hpp"
#include "node_lowering_internal.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"
#include "tessera/compiler/lowering/library_components.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::lowering::internal {

// The lowering state the library resolution needs, as plain spans over module_lowering.cpp's
// entries: the project files' paths (for the staged-sources test), the entry being resolved
// (its component references and source), and where a refusal is recorded.
struct LibraryProjectState {
    std::span<const std::string_view> files; // project file paths, in lowering order
    std::optional<jsx::Diagnostic> error;
};

struct LibraryFileEntry {
    const ModuleSource* source = nullptr;
    std::vector<ComponentRef>* component_refs = nullptr;
};

// Reports `code`/`message` unless a refusal was already recorded (module_lowering.cpp's `fail`).
void library_fail(LibraryProjectState& state, const ModuleSource& source, std::string_view code,
                  std::string message, jsx::Span span);

// True when `specifier` names the bundled package and no staged sources under a configured
// `tessera-ui` root shadow the registry.
[[nodiscard]] bool is_bundled_library_import(const LibraryProjectState& state,
                                             std::string_view specifier,
                                             std::span<const PackageRoot> packages);

// `from "tessera-ui"` / `from "tessera-ui/<Name>"` against the bundled registry.
bool resolve_bundled_library(LibraryProjectState& state, LibraryFileEntry& entry,
                             const jsx::ModuleItem& item, const ComponentShadowing& shadowing);

} // namespace tessera::compiler::lowering::internal
