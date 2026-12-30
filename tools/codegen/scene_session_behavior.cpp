// SPDX-License-Identifier: MIT

// The preview session's behavior wiring (ADR-064 item 7, spike #658; behavior-hooks-v1.md section
// 10), split out of `scene_session.cpp` when the wiring pushed that file past the source-size
// limit.
//
// **Why it is its own unit.** Everything here is the one thing the preview does that the rest of
// the session does not: it builds the SAME `behavior::Instance` the generated base builds, from the
// same IR entry and the same registry, and drives it with the session's own normalized input.
// Keeping it together makes "the preview and the generated base agree about what a behavior is" a
// property of one file rather than a coincidence across two.

#include "scene_build.hpp"
#include "scene_session.hpp"
#include "scene_session_slots.hpp"
#include "tessera/ui/input/key_bindings.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli {
namespace {

namespace ui = tessera::ui;

// The W3C `key` string of a key code (event_payloads.hpp keeps the logical code, not the name):
// a letter is lower case unless Shift is held, as a keyboard reports it.
std::string key_name(const ui::KeyEventInfo& info) {
    struct Named {
        std::uint32_t code;
        const char* name;
    };
    constexpr Named kNamed[] = {
        {ui::key::kBackspace, "Backspace"},
        {ui::key::kTab, "Tab"},
        {ui::key::kEnter, "Enter"},
        {ui::key::kEscape, "Escape"},
        {ui::key::kSpace, " "},
        {ui::key::kInsert, "Insert"},
        {ui::key::kDelete, "Delete"},
        {ui::key::kHome, "Home"},
        {ui::key::kEnd, "End"},
        {ui::key::kPageUp, "PageUp"},
        {ui::key::kPageDown, "PageDown"},
        {ui::key::kArrowLeft, "ArrowLeft"},
        {ui::key::kArrowUp, "ArrowUp"},
        {ui::key::kArrowRight, "ArrowRight"},
        {ui::key::kArrowDown, "ArrowDown"},
        {ui::key::kAlt, "Alt"},
    };
    for (const Named& entry : kNamed) {
        if (entry.code == info.key) {
            return entry.name;
        }
    }
    if (info.key >= ui::key::kF1 && info.key < ui::key::kF1 + 12) {
        return "F" + std::to_string(info.key - ui::key::kF1 + 1);
    }
    if (info.key >= 'A' && info.key <= 'Z' && !info.shift) {
        return std::string(1, static_cast<char>(info.key - 'A' + 'a'));
    }
    if (info.key > 0 && info.key < 0x80) {
        return std::string(1, static_cast<char>(info.key));
    }
    return {};
}

// The record the evaluator reads `e.key`, `e.ctrl` ... from (the schema's KeyEvent, in its field
// order). `code` is empty: the scene event carries no physical code yet.
eval::Value key_record(const ui::KeyEventInfo& info) {
    eval::Record record;
    record.type = "KeyEvent";
    record.fields = {{"key", eval::Value::of_string(key_name(info))},
                     {"code", eval::Value::of_string("")},
                     {"repeat", eval::Value::of_bool(info.repeat)},
                     {"shift", eval::Value::of_bool(info.shift)},
                     {"ctrl", eval::Value::of_bool(info.ctrl)},
                     {"alt", eval::Value::of_bool(info.alt)},
                     {"meta", eval::Value::of_bool(info.meta)},
                     {"rtl", eval::Value::of_bool(info.rtl)}};
    return eval::Value::of_record(std::move(record));
}

eval::Value pointer_record(const ui::PointerEventInfo& info) {
    const char* kind = info.pointer_kind == ui::PointerKind::Touch ? "touch"
                       : info.pointer_kind == ui::PointerKind::Pen ? "pen"
                                                                   : "mouse";
    eval::Record record;
    record.type = "PointerEvent";
    record.fields = {{"x", eval::Value::of_float(info.x)},
                     {"y", eval::Value::of_float(info.y)},
                     {"width", eval::Value::of_float(info.width)},
                     {"height", eval::Value::of_float(info.height)},
                     {"pointerId", eval::Value::of_int(static_cast<std::int32_t>(info.pointer_id))},
                     {"pointerType", eval::Value::of_string(kind)},
                     {"button", eval::Value::of_int(info.button == ui::PointerButton::Middle  ? 1
                                                    : info.button == ui::PointerButton::Right ? 2
                                                                                              : 0)},
                     {"shift", eval::Value::of_bool(info.shift)},
                     {"ctrl", eval::Value::of_bool(info.ctrl)},
                     {"alt", eval::Value::of_bool(info.alt)},
                     {"meta", eval::Value::of_bool(info.meta)},
                     {"rtl", eval::Value::of_bool(info.rtl)}};
    return eval::Value::of_record(std::move(record));
}

// The same fixed step `dispatch()` advances its event clock by.
constexpr double kEventStepSeconds = 1.0 / 60.0;

// One evaluated option value, from the evaluator's own `Value`. A callback arg is handled by the
// caller (it becomes a handler id into the slot's table); this covers the three value kinds the
// manifest declares.
ui::behavior::ArgValue to_arg_value(const eval::Value& resolved) {
    ui::behavior::ArgValue value;
    if (const bool* boolean = resolved.as_bool()) {
        value.kind = ui::behavior::ArgValue::Kind::Bool;
        value.boolean = *boolean;
    } else if (const double* number = resolved.as_float()) {
        value.kind = ui::behavior::ArgValue::Kind::Number;
        value.number = *number;
    } else if (const std::int32_t* integer = resolved.as_int()) {
        // An IR `int` is a number option: the manifest declares `number`, and a behavior reads
        // `double`.
        value.kind = ui::behavior::ArgValue::Kind::Number;
        value.number = static_cast<double>(*integer);
    } else if (const std::string* text = resolved.as_string()) {
        value.kind = ui::behavior::ArgValue::Kind::String;
        // A view of the evaluated value, which is a temporary: the caller re-points it at storage
        // the slot owns before the view is kept.
        value.text = *text;
    }
    return value;
}

} // namespace

void PreviewSession::attach_behaviors(const SceneBuildResult& built) {
    behaviors_.clear();
    behavior_errors_.clear();
    if (component_.behaviors.empty()) {
        return;
    }
    // The ref -> scene node table the build walk filled. A ref that did not resolve (a conditional
    // branch that did not take, an empty list) has no entry, so its target stays 0 and the behavior
    // attaches nothing -- the same rule the generated base follows.
    for (const ir::Behavior& behavior : component_.behaviors) {
        PreviewBehaviorSlot slot;
        slot.name = behavior.behavior;
        for (const std::string& ref_id : behavior.targets) {
            std::uint64_t node_id = 0;
            for (const SceneBuildResult::SceneRefTarget& entry : built.ref_targets) {
                if (entry.ref == ref_id) {
                    node_id = entry.node_id;
                    break;
                }
            }
            slot.target_nodes.push_back(node_id);
        }
        // The evaluated value options, in manifest order. A callback arg carries its handler id; a
        // value arg is evaluated once here, because a behavior's options are not re-evaluated per
        // pointer move.
        for (const ir::BehaviorArg& arg : behavior.args) {
            if (!arg.handler.empty()) {
                slot.handlers.push_back(arg.handler);
                slot.args.push_back(ui::behavior::make_handler_arg(
                    static_cast<std::uint32_t>(slot.handlers.size())));
                continue;
            }
            const std::expected<eval::Value, eval::EvalError> evaluated =
                evaluator_.evaluate(arg.expr, scope_);
            if (!evaluated.has_value()) {
                // An option the evaluator cannot resolve leaves the arg at its default rather than
                // failing the whole build: a behavior with a defaulted option is still useful.
                slot.args.push_back(ui::behavior::ArgValue{});
                continue;
            }
            ui::behavior::ArgValue value = to_arg_value(*evaluated);
            if (const std::string* text = evaluated->as_string()) {
                slot.option_text.push_back(std::make_unique<std::string>(*text));
                value.text = *slot.option_text.back();
            }
            slot.args.push_back(value);
        }
        behaviors_.push_back(std::move(slot));
    }
    // Attach after the whole list exists, so a target lookup can see every node.
    for (PreviewBehaviorSlot& slot : behaviors_) {
        if (pending_ && (slot.name == "transition" || slot.name == "deferred_value")) {
            continue; // the pending session drives it (`pending_drives` in scene_pending.hpp)
        }
        std::vector<ui::Node*> nodes;
        nodes.reserve(slot.target_nodes.size());
        for (const std::uint64_t node_id : slot.target_nodes) {
            nodes.push_back(node_id == 0 ? nullptr : node_by_id(node_id));
        }
        const ui::behavior::Targets targets{nodes};
        const ui::behavior::ArgsView args{slot.args};
        // A behavior with no target (`useHotkeys`: its scope is the window) takes the untargeted
        // attach, which `attach` refuses on purpose for a behavior whose targets did not resolve.
        ui::behavior::Services services{&router_};
        services.deadline = {&ui::behavior::DeadlineTable::request_from_sink, &behavior_deadlines_};
        services.menu_aim = &menu_aim_arbiter_;
        const bool attached = slot.target_nodes.empty()
                                  ? slot.instance.attach_untargeted(slot.name, services, args)
                                  : slot.instance.attach(slot.name, targets, services, args);
        if (!attached) {
            behavior_errors_.push_back("behavior `" + slot.name +
                                       "` did not attach: its targets are not all present, or the "
                                       "registry has no such behavior");
        }
    }
}

bool PreviewSession::sync_behavior_outputs() {
    bool changed = false;
    for (std::size_t index = 0; index < behaviors_.size() && index < component_.behaviors.size();
         ++index) {
        const PreviewBehaviorSlot& slot = behaviors_[index];
        if (!slot.instance.attached()) {
            continue;
        }
        const ir::Behavior& declared = component_.behaviors[index];
        const std::span<const ui::behavior::OutputValue> outputs = slot.instance.outputs();
        for (std::size_t at = 0; at < declared.outputs.size() && at < outputs.size(); ++at) {
            const ui::behavior::OutputValue& output = outputs[at];
            const std::string id = declared.id + "." + declared.outputs[at].name;
            const auto found = scope_.find(id);
            const eval::Value* held = found != scope_.end() ? &found->second : nullptr;
            bool same = false;
            eval::Value next;
            switch (output.kind) {
            case ui::behavior::OutputValue::Kind::Bool: {
                next = eval::Value::of_bool(output.boolean);
                const bool* was = held != nullptr ? held->as_bool() : nullptr;
                same = was != nullptr && *was == output.boolean;
                break;
            }
            case ui::behavior::OutputValue::Kind::Number: {
                next = eval::Value::of_float(output.number);
                const double* was = held != nullptr ? held->as_float() : nullptr;
                same = was != nullptr && *was == output.number;
                break;
            }
            case ui::behavior::OutputValue::Kind::String: {
                next = eval::Value::of_string(std::string(output.text));
                const std::string* was = held != nullptr ? held->as_string() : nullptr;
                same = was != nullptr && *was == output.text;
                break;
            }
            case ui::behavior::OutputValue::Kind::KeyEvent:
            case ui::behavior::OutputValue::Kind::PointerEvent:
                continue; // a record only travels in a callback payload, never as an output
            }
            if (same) {
                continue;
            }
            scope_[id] = std::move(next);
            changed = true;
        }
    }
    return changed;
}

void PreviewSession::settle_behavior_outputs() {
    // Three rounds is enough for any output that depends only on the pointer and focus; a behavior
    // whose output feeds its own option would otherwise loop.
    constexpr int kMaxRounds = 3;
    for (int round = 0; round < kMaxRounds; ++round) {
        if (!sync_behavior_outputs()) {
            return;
        }
        rebuild();
        // The rebuild reset the router, which dropped the press that produced the output, so a
        // held press is put back on the new tree (same automation ids) before the pointer is
        // replayed: `press.pressed` then reads true in the tree while the button is down. Only the
        // router sees these events; the slots they reach are not run, so no handler fires twice.
        if (held_press_) {
            PreviewInput hover = *held_press_;
            hover.kind = PreviewInput::Kind::PointerMove;
            router_.dispatch(*root_, to_input_event(hover, next_timestamp_s_));
            next_timestamp_s_ += kEventStepSeconds;
            router_.dispatch(*root_, to_input_event(*held_press_, next_timestamp_s_));
            next_timestamp_s_ += kEventStepSeconds;
        }
        if (has_pointer_) {
            PreviewInput move;
            move.kind = PreviewInput::Kind::PointerMove;
            move.x = pointer_x_;
            move.y = pointer_y_;
            router_.dispatch(*root_, to_input_event(move, next_timestamp_s_));
            next_timestamp_s_ += kEventStepSeconds;
        }
        refresh_behaviors();
    }
}

void PreviewSession::refresh_behaviors() {
    for (PreviewBehaviorSlot& slot : behaviors_) {
        if (!slot.instance.attached()) {
            continue;
        }
        slot.instance.refresh(ui::behavior::ArgsView{slot.args});
    }
}

bool PreviewSession::run_behavior_accelerator(std::uint32_t fired) {
    if (fired == ui::kInvalidBindingId) {
        return false;
    }
    for (const PreviewBehaviorSlot& slot : behaviors_) {
        const std::uint32_t id = slot.instance.handler_for_binding(fired);
        if (id == 0 || id > slot.handlers.size()) {
            continue;
        }
        const std::string& handler_id = slot.handlers[id - 1];
        const std::vector<ir::Param>* params = nullptr;
        const std::vector<ir::Action>* actions = nullptr;
        (void)resolve_body(module_, component_, handler_id, params, actions);
        if (params == nullptr || params->empty()) {
            run_handler(handler_id, actions, 0);
            return true;
        }
        // The same record the generated base builds: the behavior's own payload, whose values bind
        // the handler's parameters in order (#1178). A record type, a missing value or a value of
        // another kind than the parameter's has nothing to bind, so the handler is reported as not
        // run (the generated base refuses the same cases at build or run time).
        const ui::behavior::CallbackPayload payload = slot.instance.payload_for_binding(fired);
        std::vector<std::pair<std::string, eval::Value>> bound;
        bool all_bound = params->size() <= payload.count;
        for (std::size_t at = 0; all_bound && at < params->size(); ++at) {
            const ir::Param& param = (*params)[at];
            const ui::behavior::OutputValue& value = payload.values[at];
            using Kind = ui::behavior::OutputValue::Kind;
            if (param.type == "bool" && value.kind == Kind::Bool) {
                bound.emplace_back(param.name, eval::Value::of_bool(value.boolean));
            } else if (param.type == "int" && value.kind == Kind::Number) {
                bound.emplace_back(param.name,
                                   eval::Value::of_int(static_cast<std::int32_t>(value.number)));
            } else if (param.type == "float" && value.kind == Kind::Number) {
                bound.emplace_back(param.name, eval::Value::of_float(value.number));
            } else if (param.type == "string" && value.kind == Kind::String) {
                bound.emplace_back(param.name, eval::Value::of_string(std::string(value.text)));
            } else if (param.type == "KeyEvent" && value.kind == Kind::KeyEvent) {
                bound.emplace_back(param.name, key_record(value.key_event));
            } else if (param.type == "PointerEvent" && value.kind == Kind::PointerEvent) {
                bound.emplace_back(param.name, pointer_record(value.pointer_event));
            } else {
                all_bound = false;
            }
        }
        if (!all_bound) {
            run_handler(handler_id, nullptr, 0);
            return true;
        }
        // A parameter is read by name, so it lives in the component's scope for the run only: a
        // state id is `state::...`, so no state can share the name, and the entries are gone
        // before the tree is rebuilt from the scope.
        eval::Scope& scope = *frames_[0].scope;
        for (auto& [name, value] : bound) {
            scope[name] = std::move(value);
        }
        run_handler(handler_id, actions, 0);
        for (const auto& entry : bound) {
            scope.erase(entry.first);
        }
        return true;
    }
    return false;
}

void PreviewSession::detach_behaviors() {
    for (PreviewBehaviorSlot& slot : behaviors_) {
        slot.instance.detach();
    }
}

std::span<const ui::behavior::OutputValue>
PreviewSession::behavior_outputs(std::size_t index) const {
    if (index >= behaviors_.size()) {
        return {};
    }
    return behaviors_[index].instance.outputs();
}

std::string_view PreviewSession::behavior_name(std::size_t index) const {
    if (index >= behaviors_.size()) {
        return {};
    }
    return behaviors_[index].name;
}

bool PreviewSession::behavior_attached(std::size_t index) const {
    return index < behaviors_.size() && behaviors_[index].instance.attached();
}

} // namespace tessera::compiler::codegen::cli
