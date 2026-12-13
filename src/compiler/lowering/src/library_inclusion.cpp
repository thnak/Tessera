// SPDX-License-Identifier: MIT

#include "library_inclusion.hpp"
#include "tessera/compiler/lowering/library_components.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

// The library components a library component instantiates (ADR-133: `Field` composes
// `FieldLabel` and `FieldStatus`), so a module that imports one receives the others too.
void add_nested_names(const ir::Node& node, std::vector<std::string>& names) {
    if (node.kind == ir::NodeKind::Component) {
        for (const LibraryComponent& item : library_components()) {
            if (item.id == node.component &&
                std::find(names.begin(), names.end(), item.name) == names.end()) {
                names.emplace_back(item.name);
            }
        }
    }
    for (const ir::Node& child : node.children) {
        add_nested_names(child, names);
    }
    if (node.fallback) {
        add_nested_names(*node.fallback, names);
    }
    if (node.item_template) {
        add_nested_names(*node.item_template, names);
    }
}

} // namespace

void add_referenced_library_components(std::span<const std::span<const ComponentRef>> references,
                                       std::vector<ir::Component>& components) {
    // Library components are IR data, not project files: include each referenced one once. A
    // project component of the same name wins (the local declaration is the reference target), so
    // the built-in declaration is only added when the name is not declared anywhere.
    // The reference's id names the library component; its local tag may be a rename
    // (`import { Field as Row }`), so the lookup is by id, and the declaration keeps its own name.
    std::vector<std::string> referenced_library;
    for (const std::span<const ComponentRef> file_references : references) {
        for (const ComponentRef& reference : file_references) {
            const std::span<const LibraryComponent> registry = library_components();
            const auto found =
                std::find_if(registry.begin(), registry.end(),
                             [&](const LibraryComponent& item) { return item.id == reference.id; });
            if (found == registry.end()) {
                continue;
            }
            const std::string name(found->name);
            if (std::find(referenced_library.begin(), referenced_library.end(), name) ==
                referenced_library.end()) {
                referenced_library.push_back(name);
            }
        }
    }
    // Close over the library components the referenced ones instantiate.
    for (std::size_t i = 0; i < referenced_library.size(); ++i) {
        const ir::Component component =
            make_library_component(*find_library_component(referenced_library[i]));
        add_nested_names(component.root, referenced_library);
    }
    std::sort(referenced_library.begin(), referenced_library.end());
    for (const std::string& name : referenced_library) {
        const bool declared =
            std::any_of(components.begin(), components.end(),
                        [&](const ir::Component& component) { return component.name == name; });
        if (!declared) {
            components.push_back(make_library_component(*find_library_component(name)));
        }
    }
    add_synthesized_field_components(components);
}

// Issue #1140 item 1: a synthesized `Field` (the label+input pair) references `comp::Field`
// without an import, so the bundled declaration (and the FieldLabel/FieldStatus parts it composes,
// ADR-133) joins whenever a lowered component tree names it -- unless a project component of that
// name already won.
bool tree_names_synthesized_field(const ir::Node& node) {
    if (node.component == "comp::Field") {
        return true;
    }
    for (const ir::Node& child : node.children) {
        if (tree_names_synthesized_field(child)) {
            return true;
        }
    }
    if (node.fallback && tree_names_synthesized_field(*node.fallback)) {
        return true;
    }
    if (node.item_template && tree_names_synthesized_field(*node.item_template)) {
        return true;
    }
    return false;
}

void add_synthesized_field_components(std::vector<ir::Component>& components) {
    const bool names_field =
        std::any_of(components.begin(), components.end(), [](const ir::Component& component) {
            return tree_names_synthesized_field(component.root);
        });
    const bool declared =
        std::any_of(components.begin(), components.end(),
                    [](const ir::Component& component) { return component.name == "Field"; });
    if (!names_field || declared) {
        return;
    }
    for (const char* name : {"Field", "FieldLabel", "FieldStatus"}) {
        const bool part_declared =
            std::any_of(components.begin(), components.end(),
                        [name](const ir::Component& component) { return component.name == name; });
        if (!part_declared) {
            if (const LibraryComponent* library = find_library_component(name)) {
                components.push_back(make_library_component(*library));
            }
        }
    }
}

} // namespace tessera::compiler::lowering::internal
