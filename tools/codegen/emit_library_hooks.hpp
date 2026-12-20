// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/component.hpp"

#include <string>

// The hook-bearing half of the build-time library component IR writer (issue #1800). The
// presentational writer (issue #70) emitted props and a node tree only; the compiled-component
// registry also carries the components' state cells, handlers, effects, refs, behaviors, services,
// resources, observables and mutations, so an interpreted element can instantiate a component that
// has them without lowering its package source at run time.
//
// Kept apart from `emit_library_components.cpp` so both translation units stay inside the file-size
// limit. The text is a pure function of the IR, like the rest of the writer.
namespace tessera::compiler::codegen::cli::internal {

// Appends one `ir::Component`'s hook declarations and registries to `out`. Returns false with
// `error` set when a field has no generated C++ form.
[[nodiscard]] bool emit_component_hooks(std::string& out, const ir::Component& component,
                                        std::string& error);

} // namespace tessera::compiler::codegen::cli::internal
