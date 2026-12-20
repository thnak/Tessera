// SPDX-License-Identifier: MIT

#pragma once

#include "genui_compile.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/lowering/library_components.hpp"

#include <cstddef>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The compiled-component registry at the interpreted/compiled boundary (ADR-140 section 4,
// issue #1800).
//
// The table is generated at build time from `packages/tessera-ui/*.tsx` and compiled into
// `tessera_library_components`: component name plus package version, a typed prop description, and
// the factory that rebuilds the component's lowered declaration. It is the untrusted profile's
// allow list, so a name that is not in it is a diagnostic in `compile()`, never a fallback to the
// package source.
//
// `CompiledProps` is the value struct of the boundary: one per compiled component instance, built
// once per update from the prop cells the scene build evaluated. Nothing here runs per frame.
namespace tessera::genui_spike {

namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;
namespace lowering = tessera::compiler::lowering;

// One converted prop. Its `type` is the registry's generated description (`string`, `bool`,
// `float`, `children`, `callback`, ...), not a second value model: the evaluated `Value` stays the
// value, and the description tells a host what it may read.
struct CompiledPropValue {
    std::string name;
    std::string type;
    bool optional = false;
    eval::Value value;
};

// The props of one compiled component instance for one update. `callbacks` carries the caller's
// handler ids, so a callback prop re-enters the evaluator as a handler call in the caller's frame.
struct CompiledProps {
    std::string component;
    std::string package;
    std::string version;
    std::vector<CompiledPropValue> props;
    std::vector<std::pair<std::string, std::string>> callbacks;
};

class ComponentRegistry {
public:
    // The build-generated table, sorted by name.
    [[nodiscard]] static std::span<const lowering::LibraryComponent> linked();
    [[nodiscard]] static const lowering::LibraryComponent* find(std::string_view name);
    [[nodiscard]] static bool contains(std::string_view name);

    // True when `component` is a compiled component of the registry: same name and id, and a source
    // under the package root the registry was generated from. A same-named user component is not a
    // compiled one.
    [[nodiscard]] static bool is_compiled(const ir::Component& component);

    // Converts one instance's evaluated prop cells into its value struct. Callback and `children`
    // props carry no value cell; a callback is recorded from `callbacks` instead. Deterministic and
    // allocation-bounded by the prop count.
    [[nodiscard]] static CompiledProps bind(const lowering::LibraryComponent& component,
                                            const eval::Scope& callee_scope,
                                            const std::map<std::string, std::string>& callbacks);
};

} // namespace tessera::genui_spike
