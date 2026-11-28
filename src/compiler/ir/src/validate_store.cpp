// SPDX-License-Identifier: MIT

// Module-level store checks (docs/specs/ir-v1.md section 2.3, issue #1102): the identity of each
// store, its seed value and the pure expressions of its action sets.

#include "validate_internal.hpp"

#include <string>
#include <unordered_set>

namespace tessera::compiler::ir {
namespace {

const RecordMember* find_member(const RecordType& record, const std::string& name) {
    for (const RecordMember& member : record.members) {
        if (member.name == name) {
            return &member;
        }
    }
    return nullptr;
}

void check_action(ValidationContext& context, const Store& store, const RecordType* record,
                  const StoreAction& action) {
    // The state and the parameters are action locals, like the parameters of a handler.
    LocalNames locals{"state"};
    std::unordered_set<std::string> seen;
    for (const Param& param : action.params) {
        validate_type(context, param.type, store.source);
        if (param.name == "state" || !seen.insert(param.name).second) {
            context.report("TESSERA_IR_DUPLICATE_ID",
                           "store `" + store.name + "` action `" + action.name +
                               "` declares the parameter `" + param.name + "` twice",
                           store.source);
        }
        locals.push_back(param.name);
    }
    if (action.sets.empty()) {
        context.report("TESSERA_IR_MALFORMED",
                       "store `" + store.name + "` action `" + action.name + "` has no set",
                       store.source);
    }
    const ComponentScope scope;
    for (const StoreSet& set : action.sets) {
        for (const RecordField& field : set.fields) {
            if (record != nullptr && find_member(*record, field.name) == nullptr) {
                context.report("TESSERA_IR_RECORD_VALUE",
                               "store `" + store.name + "` action `" + action.name + "` sets `" +
                                   field.name + "`, which `" + record->name + "` has no member",
                               store.source);
            }
            require_expr(context, scope, locals, field.value.get(), store.source,
                         "the value of `" + field.name + "`");
        }
    }
}

} // namespace

void check_stores(ValidationContext& context) {
    std::unordered_set<std::string> names;
    for (std::size_t i = 0; i < context.module.stores.size(); ++i) {
        const Store& store = context.module.stores[i];
        validate_span(context, store.source, "store `" + store.name + "`");
        if (store.name.empty() || store.id != "tessera.store." + store.name) {
            context.report("TESSERA_IR_MALFORMED",
                           "store `" + store.name + "` must have the id tessera.store.<name>",
                           store.source);
        }
        if (!names.insert(store.name).second) {
            context.report("TESSERA_IR_DUPLICATE_ID", "duplicate store `" + store.name + "`",
                           store.source);
        }
        if (i > 0 && !(context.module.stores[i - 1].name < store.name)) {
            context.report("TESSERA_IR_ORDER", "stores must be sorted by name", store.source);
        }
        const auto record = context.types.find(store.state_type);
        if (record == context.types.end()) {
            context.report("TESSERA_IR_UNKNOWN_TYPE",
                           "store `" + store.name + "` has the state type `" + store.state_type +
                               "`, which is not a declared record",
                           store.source);
        } else {
            // The state type is named by a store, so the record is used.
            validate_type(context, store.state_type, store.source);
        }
        if (store.initial == nullptr || store.initial->kind != ExprKind::Record) {
            context.report("TESSERA_IR_MALFORMED",
                           "store `" + store.name + "` needs a record as its initial state",
                           store.source);
        } else {
            validate_record_expr(context, ComponentScope{}, {}, *store.initial, &store.state_type,
                                 store.source);
        }
        std::unordered_set<std::string> actions;
        for (const StoreAction& action : store.actions) {
            if (!actions.insert(action.name).second) {
                context.report("TESSERA_IR_DUPLICATE_ID",
                               "store `" + store.name + "` declares the action `" + action.name +
                                   "` twice",
                               store.source);
            }
            check_action(context, store, record == context.types.end() ? nullptr : record->second,
                         action);
        }
    }
}

} // namespace tessera::compiler::ir
