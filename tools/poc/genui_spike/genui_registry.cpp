// SPDX-License-Identifier: MIT

#include "genui_registry.hpp"

namespace tessera::genui_spike {

std::span<const lowering::LibraryComponent> ComponentRegistry::linked() {
    return lowering::library_components();
}

const lowering::LibraryComponent* ComponentRegistry::find(std::string_view name) {
    return lowering::find_library_component(name);
}

bool ComponentRegistry::contains(std::string_view name) {
    return find(name) != nullptr;
}

bool ComponentRegistry::is_compiled(const ir::Component& component) {
    const lowering::LibraryComponent* entry = find(component.name);
    if (entry == nullptr || entry->id != component.id) {
        return false;
    }
    // The compiled declaration's source span names the package file the registry was generated
    // from; a user component that happens to share the name does not.
    const std::string prefix = "packages/" + std::string(entry->package) + "/";
    return component.source.file.starts_with(prefix);
}

CompiledProps ComponentRegistry::bind(const lowering::LibraryComponent& component,
                                      const eval::Scope& callee_scope,
                                      const std::map<std::string, std::string>& callbacks) {
    CompiledProps bound;
    bound.component = std::string(component.name);
    bound.package = std::string(component.package);
    bound.version = std::string(component.version);
    bound.props.reserve(component.props.size());
    for (const lowering::LibraryProp& prop : component.props) {
        // A callback is not a value: its handler id is in `callbacks`. A `children` prop is a slot
        // the scene build splices, not a cell. Neither is converted.
        if (prop.type == "children" || prop.type == "callback" ||
            prop.type.starts_with("callback<")) {
            continue;
        }
        const auto found = callee_scope.find("prop::" + std::string(prop.name));
        if (found == callee_scope.end()) {
            continue; // an optional prop the caller omitted and the declaration has no default
        }
        bound.props.push_back(CompiledPropValue{std::string(prop.name), std::string(prop.type),
                                                prop.optional, found->second});
    }
    bound.callbacks.reserve(callbacks.size());
    for (const auto& [event, handler] : callbacks) {
        bound.callbacks.emplace_back(event, handler);
    }
    return bound;
}

} // namespace tessera::genui_spike
