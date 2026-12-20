// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/component.hpp"

#include <span>
#include <string_view>

// Library components of docs/design/component-library.md that the compiler resolves from an
// `import { <Name> } from "tessera-ui"` when the project does not stage the package sources
// (docs/specs/jsx-subset-v1.md section 4). A library component is an ordinary IR component: it
// declares props and a node tree, so lowering emits a `Component` node and codegen instantiates it
// through the ordinary component path. There is no intrinsic node kind for any library component
// (docs/specs/forms-and-validation-v1.md section 5, Q-09).
//
// The declarations are authored in `packages/tessera-ui/*.tsx` and lowered at build time by
// `tessera_codegen --emit-library-cpp`; the generated data is compiled into `tessera_lowering`.
// The same table is the interpreted tier's compiled-component registry and allow list: name plus
// package version to a typed prop description and a factory (ADR-140 section 4, issue #1800).
// See docs/design/component-library.md section 3.5 for the generation contract.
namespace tessera::compiler::lowering {

// One typed prop of a library component, generated from its TSX props type. This is the boundary
// description an interpreter host uses to convert an interpreted element's prop values to the
// compiled component's typed props (ADR-140 section 4); it is not consulted by the ordinary
// lowering, which resolves props through the IR declaration itself.
struct LibraryProp {
    std::string_view name;
    std::string_view type; // the IR type (`string`, `bool`, `callback`, `children`, ...)
    bool optional = false;
};

// One built-in component: the JSX tag, the IR component id, the package it belongs to, and the
// factory that rebuilds its build-time lowered declaration.
//
// ADR-140 section 4: name plus package version identifies a compiled component, and the generated
// registry is the untrusted interpreter profile's allow list. A lookup that misses is reported by
// the caller; there is no fallback to interpreting the package source.
struct LibraryComponent {
    std::string_view name;              // JSX tag and generated struct name
    std::string_view id;                // IR component id, `comp::<Name>`
    std::string_view package;           // owning package (`tessera-ui`)
    std::string_view version;           // the package version the declaration was generated from
    std::span<const LibraryProp> props; // typed prop description, source order
    // The build-time factory: it constructs the component's lowered IR. Called once per compiled
    // unit that references the component, never per frame.
    ir::Component (*factory)() = nullptr;
};

// The built-in library components, sorted by name (deterministic). The registry is generated from
// the TSX sources; this entry point only exposes it.
[[nodiscard]] std::span<const LibraryComponent> library_components();

// The built-in component named `name`, or nullptr when the name is not a library component.
[[nodiscard]] const LibraryComponent* find_library_component(std::string_view name);

// The IR declaration of one library component: its declared prop records (docs/specs/forms-and-
// validation-v1.md section 5.1) and the node tree it builds, including a static `children` slot
// that a Field wrapper places around the caller's widget. Deterministic: the same component always
// yields the same IR, with source spans that name the real TSX file under `packages/tessera-ui/`.
[[nodiscard]] ir::Component make_library_component(const LibraryComponent& component);

} // namespace tessera::compiler::lowering
