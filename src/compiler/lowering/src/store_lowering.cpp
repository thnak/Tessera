// SPDX-License-Identifier: MIT

// The zustand store shim, lowering half (docs/specs/ir-v1.md section 2.3, issue #1102). The shim
// pass validated each `create` declaration and left its seed object and its `set` partials in the
// AST; this turns them into `ir::Store`: a `record` expression for the initial state and, per
// action, the written members of each partial as pure expressions over `state` and the action's
// parameters.

#include "module_css.hpp"
#include "record_internal.hpp"
#include "store_lowering.hpp"
#include "tessera/compiler/jsx/store_decl.hpp"
#include "tessera/compiler/lowering/name_resolver.hpp"
#include "tessera/compiler/lowering/source_span.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

// What an action's partial may name: the current state (the callback parameter of `set((s) => ...)`
// or the `get()` the shim pass rewrote) and the action's own parameters.
class StoreNames final : public NameResolver {
public:
    StoreNames(std::string state_name, const std::vector<std::string>& params)
        : state_name_(std::move(state_name)),
          params_(params) {}

    [[nodiscard]] std::optional<std::string> resolve(std::string_view name) const override {
        const std::size_t dot = name.find('.');
        const std::string_view first = name.substr(0, dot);
        const std::string_view rest = dot == std::string_view::npos ? "" : name.substr(dot);
        if (std::ranges::find(params_, first) != params_.end()) {
            return std::string(name);
        }
        if (first == jsx::kStoreStateName || (!state_name_.empty() && first == state_name_)) {
            return "state" + std::string(rest);
        }
        return std::nullopt;
    }

private:
    std::string state_name_;
    const std::vector<std::string>& params_;
};

// A record that has only the members `partial` writes, in the record's order, so the record value
// lowerer (which wants every member of its record) checks exactly the written ones.
ir::RecordType partial_record(const ir::RecordType& record, const jsx::Expr& partial) {
    ir::RecordType result;
    result.id = record.id;
    result.name = record.name;
    result.source = record.source;
    for (const ir::RecordMember& member : record.members) {
        const bool written =
            std::ranges::any_of(partial.properties, [&](const jsx::ObjectProperty& property) {
                return property.key == member.name;
            });
        if (written) {
            ir::RecordMember copy = member;
            copy.optional = false;
            result.members.push_back(std::move(copy));
        }
    }
    return result;
}

bool lower_action(const ModuleSource& source, const jsx::StoreAction& action,
                  const ir::RecordType& record, std::span<const ir::RecordType> records,
                  ir::StoreAction& out, std::optional<jsx::Diagnostic>& error) {
    out.name = action.name;
    for (std::size_t i = 0; i < action.params.size(); ++i) {
        out.params.push_back(ir::Param{action.params[i], action.param_types[i]});
    }
    for (const jsx::StoreSet& set : action.sets) {
        const StoreNames names(set.state_name, action.params);
        RecordLoweringState state{*source.source_map, source.file, std::nullopt, &names};
        const ir::RecordType written = partial_record(record, *set.partial);
        ir::ExprPtr value = lower_record_value(state, *set.partial, written, records);
        if (!value) {
            error = std::move(state.error);
            return false;
        }
        ir::StoreSet lowered;
        lowered.fields = std::move(value->fields);
        out.sets.push_back(std::move(lowered));
    }
    return true;
}

} // namespace

std::optional<jsx::Diagnostic> lower_stores(std::span<const ModuleSource> sources,
                                            std::span<const ir::RecordType> records,
                                            std::vector<ir::Store>& out) {
    for (const ModuleSource& entry : sources) {
        const ModuleSource* source = &entry;
        for (const jsx::StoreDecl& decl : source->module->stores) {
            std::optional<jsx::Diagnostic> error;
            const ir::RecordType* record = find_record(records, decl.state_type);
            if (record == nullptr) {
                return make_diagnostic(*source, jsx::Severity::Error, "TESSERA_IR_UNKNOWN_TYPE",
                                       "the state type `" + decl.state_type + "` of `" + decl.hook +
                                           "` is not a declared record",
                                       decl.span);
            }
            ir::Store store;
            store.name = decl.name;
            store.id = "tessera.store." + decl.name;
            store.state_type = decl.state_type;
            store.source = to_source_span(*source->source_map, decl.span, source->file);
            RecordLoweringState seed{*source->source_map, source->file, std::nullopt, nullptr};
            store.initial = lower_record_value(seed, *decl.initial, *record, records);
            if (!store.initial) {
                error = std::move(seed.error);
            }
            for (const jsx::StoreAction& action : decl.actions) {
                if (error) {
                    break;
                }
                ir::StoreAction lowered;
                if (lower_action(*source, action, *record, records, lowered, error)) {
                    store.actions.push_back(std::move(lowered));
                }
            }
            if (error) {
                if (error->file.empty()) {
                    error->file = std::string(source->file);
                }
                return error;
            }
            out.push_back(std::move(store));
        }
    }
    std::ranges::sort(out, {}, &ir::Store::name);
    return std::nullopt;
}

} // namespace tessera::compiler::lowering::internal
