// SPDX-License-Identifier: MIT

#include "emit_behaviors.hpp"
#include "emit_environment.hpp"
#include "emit_record_set.hpp"
#include "emit_resources.hpp"
#include "emit_state_set.hpp"
#include "emit_storage.hpp"
#include "tessera/compiler/ir/suspense_reads.hpp"

#include <algorithm>
#include <optional>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

constexpr const char* kUpdaterParam = "tessera_previous";

// The declared record a state cell's type is exactly (`Form`, not `list<Form>`), or null. A
// wrapper-typed cell keeps one bit: a dotted ref cannot index it.
const ir::RecordType* record_of_cell(std::string_view ir_type,
                                     std::span<const ir::RecordType> records) {
    for (const ir::RecordType& record : records) {
        if (record.name == ir_type) {
            return &record;
        }
    }
    return nullptr;
}

const ir::State* find_state(const ir::Component& component, std::string_view id) {
    for (const ir::State& state : component.state) {
        if (state.id == id) {
            return &state;
        }
    }
    return nullptr;
}

// ADR-067 item 4: a transition-marked setter starts the transition under the resource's current
// epoch *before* it assigns, so `isPending` is true from the moment the change is applied. The mark
// is inert without a `Suspense`/transition surface, which is the default.
bool emit_transition_begin(const ir::Action& action, const ir::Component& component,
                           bool record_cell, const std::string& value, std::string& body,
                           std::string& error) {
    // An unchanged value starts no fetch, so it starts no transition: the mark would wait for an
    // epoch that never comes (#960). A record cell is compared per field, so its mark is not
    // guarded.
    if (!record_cell) {
        body += "if (!(" + member_name(action.target) + " == " + value + ")) {\n";
    }
    // A deferred value settles on what the UI showed before the change, so it reads (and
    // remembers) its argument while nothing is pending.
    for (const std::string& call : deferred_accessor_calls(component)) {
        body += "(void)" + call + ";\n";
    }
    if (uses_resources(component)) {
        // #656: the change starts a fetch for the new key, which the host performs and which bumps
        // the resource epoch by exactly one; the mark waits for that epoch.
        std::size_t index = 0;
        if (!transition_resource(component, action.target, index, error)) {
            return false;
        }
        body += "pending_transition_.begin(" + resource_view_member(component.resources[index]) +
                ".read().epoch + 1);\n";
    } else {
        body += "pending_transition_.begin(pending_resource_.epoch());\n";
    }
    // `isPending` changed: the bindings that read it (and a resource's status) refresh in the
    // apply_state() this handler ends with.
    body += "dirty_.set(" + dirty_bit_name(std::string(kPendingCell)) + ");\n";
    if (!record_cell) {
        body += "}\n";
    }
    return true;
}

// A resource keyed by `target`: once the write commits, bind the new key (a `ResourceProvider`
// starts the fetch), so the update this handler asks for already sees the loading state.
void emit_resource_rekey(const ir::Action& action, const ir::Component& component,
                         std::string& body) {
    const std::optional<std::size_t> keyed = ir::resource_keyed_by(component, action.target);
    if (!keyed) {
        return;
    }
    if (!action.transition) {
        body += after_commit_line("pending_sync") + "\n";
        return;
    }
    // The new key is a new store entry with its own epoch: the mark follows it.
    body += "{\nusing Owner = std::remove_pointer_t<decltype(this)>;\n"
            "tessera::ui::after_commit(this, [](void* context) {\n"
            "auto* const owner = static_cast<Owner*>(context);\n"
            "if (owner->sync_resource_keys()) {\n"
            "owner->pending_transition_.begin(owner->" +
            resource_view_member(component.resources[*keyed]) +
            ".read().epoch);\n}\nowner->pending_sync();\n});\n}\n";
}

} // namespace

std::string state_set_line(const std::string& id, const std::string& value) {
    const std::string member = member_name(id);
    return "tessera::ui::set_state(" + member + ", " + value + ", dirty_, kBit_" + member + ");\n";
}

std::string after_commit_line(const std::string& method) {
    return "tessera::ui::after_commit_call<&std::remove_pointer_t<decltype(this)>::" + method +
           ">(this);";
}

void bind_updater_param(const ir::Action& action, const ir::Component& component,
                        LocalBindings& locals) {
    if (action.kind != ir::ActionKind::Set || action.item.empty()) {
        return;
    }
    if (const ir::State* const state = find_state(component, action.target)) {
        locals.insert(locals.begin(), LocalBinding{action.item, kUpdaterParam, state->type});
    }
}

bool needs_state_batch(std::span<const ir::Action> actions) {
    if (actions.size() > 1) {
        return true;
    }
    return std::ranges::any_of(actions, [](const ir::Action& action) {
        return action.kind == ir::ActionKind::ForEach || needs_state_batch(action.then_actions) ||
               needs_state_batch(action.else_actions);
    });
}

bool emit_state_set(const ir::Action& action, const ir::Component& component,
                    std::span<const ir::RecordType> records, const std::string& value,
                    std::string& body, std::string& error) {
    const ir::State* const state = find_state(component, action.target);
    const ir::RecordType* const record =
        state != nullptr ? record_of_cell(state->type, records) : nullptr;
    if (!action.item.empty()) {
        // The updater reads the cell's latest value of this batch, not the rendered one.
        body += "{\nconst auto& " + std::string(kUpdaterParam) + " = tessera::ui::pending_state(" +
                member_name(action.target) + ");\n(void)" + kUpdaterParam + ";\n";
    }
    if (action.transition &&
        !emit_transition_begin(action, component, record != nullptr, value, body, error)) {
        return false;
    }
    if (record != nullptr) {
        // A record-typed state cell splits into one bit per read leaf path (ADR-056 decision 1,
        // #834): a `set` of `{...state, name: x}` writes only the changed field's bit, and a
        // whole-record `set` compares field by field. Every other cell keeps its single bit.
        const bool is_update =
            action.value != nullptr && action.value->kind == ir::ExprKind::RecordUpdate;
        emit_record_set(state->id, *record, records, value,
                        is_update ? std::span<const ir::RecordField>(action.value->fields)
                                  : std::span<const ir::RecordField>(),
                        body);
        body += storage_write_line(component, action.target);
    } else {
        // A `float` cell is 32 bit (#1887 slice 3b): the value may be a binary64 expression, so
        // the store narrows explicitly instead of through an implicit (warning) conversion.
        const bool narrow = state != nullptr && state->type == "float";
        body += state_set_line(action.target, narrow ? "static_cast<float>(" + value + ")" : value);
        // ADR-110: a persisted cell (`useStorage`) stores the new value.
        body += storage_write_line(component, action.target);
        emit_resource_rekey(action, component, body);
    }
    if (!action.item.empty()) {
        body += "}\n";
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
