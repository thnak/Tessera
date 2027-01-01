// SPDX-License-Identifier: MIT

// The types of the un-annotated parameters of an arrow on a component reference's callback prop
// (`onPick={(id) => ...}`), read from the prop's declared type as TypeScript infers them.

#include "callback_params_internal.hpp"
#include "component_shadowing.hpp"
#include "hook_lowering_internal.hpp"
#include "tessera/compiler/ir/types.hpp"
#include "tessera/compiler/lowering/library_components.hpp"
#include "tessera/schema/intrinsics.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
// The declared type of prop `name` of the component `node` references: a project component from
// the callee table, else a library component. Empty when it is not known.
std::string_view callee_prop_type(const NodeState& state, const ir::Node& node,
                                  std::string_view name) {
    if (state.context.callee_props != nullptr) {
        const auto callee = state.context.callee_props->find(node.component);
        if (callee != state.context.callee_props->end()) {
            for (const CalleeProp& prop : callee->second) {
                if (prop.name == name) {
                    return prop.type;
                }
            }
            return {};
        }
    }
    constexpr std::string_view kPrefix = "comp::";
    if (!node.component.starts_with(kPrefix)) {
        return {};
    }
    const LibraryComponent* library = find_library_component(
        library_base_name(std::string_view(node.component).substr(kPrefix.size())));
    if (library != nullptr) {
        for (const LibraryProp& prop : library->props) {
            if (prop.name == name) {
                return prop.type;
            }
        }
    }
    return {};
}

std::optional<std::vector<ir::Param>> infer_callback_params(NodeState& state, const ir::Node& node,
                                                            std::string_view name,
                                                            const jsx::Expr& arrow) {
    bool unannotated = false;
    for (std::size_t i = 0; i < arrow.params.size(); ++i) {
        unannotated =
            unannotated || i >= arrow.param_types.size() || arrow.param_types[i] == nullptr;
        if (arrow.params[i].empty()) {
            return std::nullopt; // a destructuring pattern names no single value
        }
    }
    if (!unannotated) {
        return std::nullopt;
    }
    const std::string_view type = callee_prop_type(state, node, name);
    std::vector<std::string_view> values = ir::callback_param_types(type);
    if (values.empty() && schema::find_type_record(type) != nullptr) {
        values.push_back(type); // an event payload record
    }
    if (arrow.params.size() > values.size()) {
        return std::nullopt;
    }
    std::vector<ir::Param> params;
    for (std::size_t i = 0; i < arrow.params.size(); ++i) {
        std::string param_type(values[i]);
        if (i < arrow.param_types.size() && arrow.param_types[i] != nullptr) {
            // A written type wins; the generated binding checks it against the prop.
            const std::optional<std::string> written = lower_written_type(*arrow.param_types[i]);
            if (!written) {
                return std::nullopt;
            }
            param_type = *written;
        }
        params.push_back(ir::Param{arrow.params[i], std::move(param_type)});
    }
    return params;
}

} // namespace tessera::compiler::lowering::internal
