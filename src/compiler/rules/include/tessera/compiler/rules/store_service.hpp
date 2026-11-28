// SPDX-License-Identifier: MIT
//
// The service interface of a zustand-shim store (docs/design/store-i18n-shims.md, issue #1045):
// what `useService<CartStore>()` resolves against, derived from the validated `create` declaration,
// so a project needs no `ui/services.json` entry for it. One observable `state` of the record type
// and one `void` method per action. The C++ class is generated from the IR `stores` list (codegen
// `emit_store.cpp`, issue #1102) into the flat header named below.
#pragma once

#include "tessera/compiler/jsx/store_decl.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

namespace tessera::compiler::rules {

[[nodiscard]] inline services::ManifestService make_store_service(const jsx::StoreDecl& store) {
    services::ManifestService service;
    service.id = "tessera.store." + store.name;
    service.name = store.name;
    service.cpp_type = "tessera::store::" + store.name;
    service.header = store.name + ".store.hpp";
    service.observables.push_back({"state", store.state_type});
    for (const jsx::StoreAction& action : store.actions) {
        services::ManifestMethod method;
        method.name = action.name;
        method.returns = "void";
        for (std::size_t i = 0; i < action.params.size(); ++i) {
            method.params.push_back({action.params[i], action.param_types[i]});
        }
        service.methods.push_back(std::move(method));
    }
    return service;
}

} // namespace tessera::compiler::rules
