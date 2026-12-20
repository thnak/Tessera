// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/module.hpp"

#include <string>

namespace tessera::compiler::codegen::cli {

// The package the generated registry belongs to and the version its declarations were lowered
// from. `version` comes from the package's `tessera-package.json`, read by the build; an empty
// version is allowed for a fixture module with no package manifest.
struct LibraryIdentity {
    std::string package = "tessera-ui";
    std::string version;
};

// Writes the C++ translation unit that rebuilds the components of `module` as IR data (issue #70).
// The presentational-only restriction of the first writer is gone (issue #1800): state, handlers,
// effects, refs, behaviors and the rest of the component model have a generated form, because the
// registry is the interpreted tier's compiled-component allow list (ADR-140 section 4). Every
// component still carries its typed prop description, `package` and `version`, and the factory that
// rebuilds its declaration. Deterministic: the text is a pure function of the IR, with no
// timestamps and no absolute paths (the source file names must be project-relative). Returns false
// with `error` when a component cannot be expressed (malformed node id, unsupported expression) so
// the build fails instead of embedding a partial declaration.
[[nodiscard]] bool emit_library_components_cpp(const ir::IrModule& module, const std::string& path,
                                               std::string& error, LibraryIdentity identity = {});

} // namespace tessera::compiler::codegen::cli
