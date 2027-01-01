// SPDX-License-Identifier: MIT

// An application component that has the name of a `tessera-ui` component (gap V-38): the
// application keeps the name, and the library component the project also compiles is renamed to
// `TesseraUi<Name>`, so neither replaces the other (docs/specs/jsx-subset-v1.md section 4).

#pragma once

#include "tessera/compiler/lowering/node_lowering.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::lowering::internal {

// The name without the library rename, which is the bundled registry's key.
[[nodiscard]] std::string_view library_base_name(std::string_view name);

// The first component name two files declare (a component name is project-wide unique, design
// decision 3): its name and the index of the earlier file.
struct DuplicateComponent {
    std::size_t file = 0;
    std::string name;
};
[[nodiscard]] std::optional<DuplicateComponent>
find_duplicate_component(std::span<const std::span<const std::string>> declared_names);

class ComponentShadowing {
public:
    ComponentShadowing() = default;
    // A library file is one under the `tessera-ui` package root; every other file is the app's.
    ComponentShadowing(std::span<const ModuleSource> sources,
                       std::span<const PackageRoot> packages);

    // The name the component `declared` of project file `file` compiles under.
    [[nodiscard]] std::string file_name(std::size_t file, std::string_view declared) const;
    // The name the bundled library component `name` compiles under.
    [[nodiscard]] std::string library_name(std::string_view name) const;

    // Gives the lowered component of file `file`, and its bindings, the name it compiles under.
    void rename(std::size_t file, ir::Component& component,
                std::vector<ir::Binding>& bindings) const;

    // One `TESSERA_COMPONENT_SHADOWS_LIBRARY` per renamed library component in `components`, at
    // the application declaration that took its name.
    void report(std::span<const ir::Component> components,
                std::vector<LoweringWarning>& warnings) const;

private:
    struct AppComponent {
        std::string_view name;
        const ModuleSource* source = nullptr;
        jsx::Span span;
    };
    [[nodiscard]] const AppComponent* find(std::string_view name) const;

    std::vector<bool> library_files_;
    std::vector<AppComponent> app_;
};

} // namespace tessera::compiler::lowering::internal
