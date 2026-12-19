// SPDX-License-Identifier: MIT

#include "emit_behavior_callbacks.hpp"
#include "events/emit_events.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

namespace tessera::compiler::codegen::internal {

bool model_backed_behavior(const ir::Behavior& behavior) {
    return behavior.behavior == "transition" || behavior.behavior == "deferred_value";
}

std::vector<CallbackSlot> callback_slots(const ir::Component& component) {
    std::vector<CallbackSlot> slots;
    for (const ir::Behavior& behavior : component.behaviors) {
        if (model_backed_behavior(behavior)) {
            continue;
        }
        for (const ir::BehaviorArg& arg : behavior.args) {
            if (!arg.handler.empty()) {
                slots.push_back({&behavior, &arg, static_cast<std::uint32_t>(slots.size() + 1)});
            }
        }
    }
    return slots;
}

std::uint32_t callback_id(const std::vector<CallbackSlot>& slots, const ir::BehaviorArg& arg) {
    for (const CallbackSlot& slot : slots) {
        if (slot.arg == &arg) {
            return slot.id;
        }
    }
    return 0;
}

// The most values the engine's CallbackPayload carries (behavior.hpp), mirrored here because the
// compiler does not include engine headers.
constexpr std::size_t kMaxCallbackValues = 4;

// The C++ statements that run the handler a callback arg names. A payload-free handler is called
// with an empty `Event`. A handler that takes scalar or string parameters is called with the
// values of the behavior's `CallbackPayload` (a local named `payload` in the dispatch), after a
// kind check: a behavior whose payload does not carry that kind runs nothing rather than reading
// a field of the wrong type. Each parameter takes the next value in order (#1178), up to the
// engine's CallbackPayload::kMaxValues. A `KeyEvent`/`PointerEvent` parameter reads the record the
// payload carries by value (#1188); any other record has no engine value to build it from.
std::optional<std::vector<std::string>>
callback_call(const ir::Component& component, const std::vector<const ir::Binding*>& bindings,
              const CallbackSlot& slot, std::string& error) {
    const std::string& target = slot.arg->handler;
    const std::string where =
        "behavior `" + slot.behavior->id + "` option `" + slot.arg->name + "`";
    const std::vector<ir::Param>* params = nullptr;
    std::string method;
    if (target.rfind("handler::", 0) == 0) {
        for (const ir::Handler& handler : component.handlers) {
            if (handler.id == target) {
                params = &handler.params;
                method = method_name(handler.id);
                break;
            }
        }
    } else if (target.rfind("bind::", 0) == 0) {
        for (const ir::Binding* binding : bindings) {
            if (binding->id != target) {
                continue;
            }
            if (binding->kind != ir::BindingKind::Event) {
                error = where + ": binding `" + target + "` is not an event binding";
                return std::nullopt;
            }
            params = &binding->params;
            method = binding->region;
            break;
        }
    }
    if (params == nullptr) {
        error = where + " names unknown handler `" + target + "`";
        return std::nullopt;
    }
    if (params->empty()) {
        return std::vector<std::string>{"this->" + method + "(tessera::ui::Event{});"};
    }
    if (params->size() > kMaxCallbackValues) {
        error = where + ": handler `" + target + "` takes more than " +
                std::to_string(kMaxCallbackValues) +
                " parameters, the most a behavior callback carries";
        return std::nullopt;
    }
    // One value per parameter, in the manifest's payload order (#1178). Each is checked for its
    // kind before any is read, so a payload that is short or of another kind runs nothing.
    std::string guard = "if (payload.count < " + std::to_string(params->size());
    std::string args;
    for (std::size_t i = 0; i < params->size(); ++i) {
        const std::string& type = (*params)[i].type;
        const std::string slot_value = "payload.values[" + std::to_string(i) + "]";
        std::string kind;
        std::string value;
        if (type == "bool") {
            kind = "Bool";
            value = slot_value + ".boolean";
        } else if (type == "int") {
            kind = "Number";
            value = "static_cast<int>(" + slot_value + ".number)";
        } else if (ir::is_floating_type(type)) {
            kind = "Number";
            value = "static_cast<float>(" + slot_value + ".number)";
        } else if (type == "string") {
            kind = "String";
            value = "std::string(" + slot_value + ".text)";
        } else if (type == "KeyEvent") {
            kind = "KeyEvent";
            value = slot_value + ".key_event";
        } else if (type == "PointerEvent") {
            kind = "PointerEvent";
            value = slot_value + ".pointer_event";
        } else {
            error = where + ": handler `" + target + "` takes `" + type +
                    "`, but a behavior callback carries only bool, int, float, string, KeyEvent "
                    "and PointerEvent values";
            return std::nullopt;
        }
        guard += " || " + slot_value + ".kind != tessera::ui::behavior::OutputValue::Kind::" + kind;
        args += (i == 0 ? "" : ", ") + value;
    }
    guard += ") {";
    return std::vector<std::string>{guard, "    return false;", "}",
                                    "this->" + method + "(" + args + ");"};
}

} // namespace tessera::compiler::codegen::internal
