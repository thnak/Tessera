// SPDX-License-Identifier: MIT

// The cross-file import bindings the drivers run before `expand_shims` (issue #1113 stores,
// issue #1187 item 1 outlet types): each walks the importer's import items for one source and
// records, under the local name the import binds, what the declaring module exports. Split out of
// shim_expansion.cpp at the source-size gate; the declarations stay in shim_expansion.hpp.

#include "hook_expansion_internal.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <string_view>

namespace tessera::compiler::jsx {

namespace {

bool is_bound_import(const ModuleItem& item, std::string_view source) {
    return item.kind == ItemKind::Import && !item.side_effect && item.source == source;
}

} // namespace

void import_stores(Module& importer, const Module& declaring, std::string_view import_source) {
    for (const ModuleItem& item : importer.items) {
        if (!is_bound_import(item, import_source)) {
            continue;
        }
        for (const ImportName& name : item.names) {
            for (const StoreDecl& store : declaring.stores) {
                if (store.hook == name.name) {
                    importer.imported_stores.push_back(
                        ImportedStore{&store, std::string(name.local())});
                }
            }
        }
    }
}

void import_outlet_types(Module& importer, const Module& declaring,
                         std::string_view import_source) {
    for (const ModuleItem& item : importer.items) {
        if (!is_bound_import(item, import_source)) {
            continue;
        }
        for (const ImportName& name : item.names) {
            for (const ModuleItem& candidate : declaring.items) {
                if (candidate.kind != ItemKind::TypeAlias || candidate.name != name.name ||
                    !candidate.type || candidate.type->kind != TypeKind::Object) {
                    continue;
                }
                // One entry per imported name: a second import of the same source (or the same
                // name) must not duplicate the binding the shim looks up.
                bool bound = false;
                for (const ImportedOutletType& existing : importer.imported_outlet_types) {
                    if (existing.local == name.local()) {
                        bound = true;
                        break;
                    }
                }
                if (!bound) {
                    importer.imported_outlet_types.push_back(
                        ImportedOutletType{std::string(name.local()), candidate.name,
                                           internal::clone_type(*candidate.type)});
                }
                break; // the first declaration of the name wins, as the lowering's table does
            }
        }
    }
}

} // namespace tessera::compiler::jsx
