// SPDX-License-Identifier: MIT

// Component lifecycle emission (docs/design/compiler.md section 11): `useEffect` deps-hash helpers
// plus mount/update_effects/unmount, and the ref-target assignment the generated build() performs.

#include "core/emit_common.hpp"
#include "emit_lifecycle.hpp"
#include "hooks/emit_async_effects.hpp"
#include "hooks/emit_behavior_options.hpp"
#include "hooks/emit_item_instances.hpp"
#include "hooks/emit_observables.hpp"
#include "hooks/emit_resources.hpp"
#include "hooks/emit_services.hpp"
#include "hooks/emit_storage.hpp"
#include "hooks/emit_timers.hpp"
#include "nodes/emit_overlay.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

std::string effect_state_name(std::string_view effect_id) {
    return member_name(effect_id) + "state_";
}

const ir::Binding* find_binding(const std::vector<const ir::Binding*>& bindings,
                                std::string_view id) {
    for (const ir::Binding* binding : bindings) {
        if (binding->id == id) {
            return binding;
        }
    }
    return nullptr;
}

// The statement that runs an effect's cleanup: the inline handler member (#1235) or the
// developer's `bind::` thunk.
bool cleanup_call(const std::vector<const ir::Binding*>& bindings, const ir::Effect& effect,
                  std::string& call, std::string& error) {
    if (effect.cleanup.rfind("handler::", 0) == 0) {
        call = method_name(effect.cleanup) + "(tessera::ui::Event{});";
        return true;
    }
    const ir::Binding* cleanup = find_binding(bindings, effect.cleanup);
    if (cleanup == nullptr) {
        return fail(error,
                    "effect `" + effect.id + "` names unknown cleanup `" + effect.cleanup + "`");
    }
    call = cleanup->region + "();";
    return true;
}

// Resolves one effect dependency to its generated member and C++ type. A record-typed cell is
// allowed (its type now has a generated `hash_value`, ADR-051 implementation note #834); the
// caller picks the hash spelling from `is_record`.
bool dep_member(const ir::Component& component, const ir::IrModule& module, std::string_view dep,
                std::string& member, std::string& type, bool& is_record, std::string& error) {
    const auto resolve_record = [&](std::string_view ir_type) {
        return find_record_type(module, ir_type) != nullptr;
    };
    for (const ir::State& state : component.state) {
        if (state.id == dep) {
            const std::optional<std::string> mapped = cpp_type(state.type, module.types);
            if (!mapped) {
                return fail(error,
                            "effect dep `" + std::string(dep) + "` has a type with no C++ form");
            }
            member = member_name(state.id);
            type = *mapped;
            is_record = resolve_record(state.type);
            return true;
        }
    }
    for (const ir::Prop& prop : component.props) {
        if ("prop::" + prop.name != dep) {
            continue;
        }
        const std::optional<std::string> mapped = cpp_type(prop.type, module.types);
        if (!mapped) {
            return fail(error, "effect dep `" + std::string(dep) + "` has a type with no C++ form");
        }
        member = member_name("prop::" + prop.name);
        type = *mapped;
        is_record = resolve_record(prop.type);
        return true;
    }
    for (const ir::AnimatedValue& value : component.animated_values) {
        if (value.id == dep) {
            const std::optional<std::string> mapped = cpp_type(value.type, module.types);
            if (!mapped) {
                return fail(error,
                            "effect dep `" + std::string(dep) + "` has a type with no C++ form");
            }
            member = member_name(value.id);
            type = *mapped;
            is_record = resolve_record(value.type);
            return true;
        }
    }
    if (dep.rfind("beh::", 0) == 0) {
        return behavior_dep_member(component, module, dep, member, type, is_record, error);
    }
    for (const ir::Observable& observable : component.observables) {
        if (observable.id != dep) {
            continue;
        }
        const std::optional<std::string> mapped = cpp_type(observable.type, module.types);
        if (!mapped) {
            return fail(error, "effect dep `" + std::string(dep) + "` has a type with no C++ form");
        }
        // The live value through the generated accessor (the zero value before attach).
        member = observable_accessor_name(observable) + "()";
        type = *mapped;
        is_record = resolve_record(observable.type);
        return true;
    }
    return fail(error, "effect dep `" + std::string(dep) +
                           "` is not a state, prop, animated value or observable reference");
}

// A resource field as the value an effect hashes: the generated public accessors of the component
// (`res_feed_status()`, `res_feed_state()`), read through `component`.
bool resource_dep_hash_expression(const ir::Component& component, const std::string& dep,
                                  std::string& expression, std::string& error) {
    const std::size_t dot = dep.find('.');
    const std::string id = dep.substr(0, dot);
    const std::string field = dep.substr(dot + 1);
    for (const ir::Resource& resource : component.resources) {
        if (resource.id != id) {
            continue;
        }
        const std::string stem = "component." + resource_stem(resource);
        if (field == "status") {
            expression = "std::string_view(" + stem + "_status())";
        } else if (field == "error") {
            expression = "std::string_view(" + stem + "_state().error)";
        } else if (resource.type == "string") {
            expression = "std::string_view(" + stem + "_state().text)";
        } else if (resource.type == "bool") {
            expression = "(" + stem + "_state().number != 0.0)";
        } else if (resource.type == "int") {
            expression = "static_cast<std::int64_t>(" + stem + "_state().number)";
        } else if (ir::is_floating_type(resource.type)) {
            expression = stem + "_state().number";
        } else if (!resource.type.empty()) {
            // A list, record or optional (issue #1525): the data changes exactly when the
            // resource publishes a new epoch, so the epoch is the dependency.
            expression = "static_cast<std::int64_t>(" + stem + "_state().epoch)";
        } else {
            return fail(error, "effect dep `" + dep +
                                   "` reads the data of an untyped resource (the service method's "
                                   "declared return type is neither a scalar nor a declared "
                                   "record)");
        }
        return true;
    }
    return fail(error, "effect dep `" + dep + "` names no resource of this component");
}

// `obs::current.id`: the field of a record observable read through the generated accessor (the
// zero record before attach), so a field dependency re-runs the effect only when that field
// changes.
bool observable_field_dep(const ir::Component& component, const ir::IrModule& module,
                          const std::string& dep, std::string& expression, bool& is_record,
                          std::string& error) {
    const std::size_t dot = dep.find('.');
    const std::string id = dep.substr(0, dot);
    const std::string field = dep.substr(dot + 1);
    for (const ir::Observable& observable : component.observables) {
        if (observable.id != id) {
            continue;
        }
        const ir::RecordType* record = find_record_type(module, observable.type);
        if (record == nullptr) {
            return fail(error, "effect dep `" + dep + "` names a field of `" + observable.type +
                                   "`, which is not a declared record");
        }
        for (const ir::RecordMember& member : record->members) {
            if (member.name == field) {
                expression = "component." + observable_accessor_name(observable) + "()." + field;
                is_record = find_record_type(module, member.type) != nullptr;
                return true;
            }
        }
        return fail(error, "effect dep `" + dep + "`: record `" + observable.type +
                               "` has no field `" + field + "`");
    }
    return fail(error, "effect dep `" + dep + "` names no observable of this component");
}
bool emit_dep_hash(CppWriter& writer, const ir::Component& component, const ir::IrModule& module,
                   std::size_t index, const ir::Effect& effect, std::string& error) {
    writer.line("std::uint64_t dep_hash_" + std::to_string(index) + "(const " + component.name +
                "& component) {");
    ++writer.indent;
    writer.line("std::uint64_t hash = tessera::ui::kEffectHashSeed;");
    if (effect.deps.empty()) {
        // A mount-only effect (`[]`) reads nothing: keep -Wunused-parameter quiet.
        writer.line("(void)component;");
    }
    for (const std::string& dep : effect.deps) {
        if (dep.rfind("res::", 0) == 0) {
            std::string expression;
            if (!resource_dep_hash_expression(component, dep, expression, error)) {
                return false;
            }
            writer.line("hash = tessera::ui::effect_hash(hash, " + expression + ");");
            continue;
        }
        if (dep.rfind("obs::", 0) == 0 && dep.find('.') != std::string::npos) {
            // `current.id` of a record observable (#1228): the live field through the accessor.
            std::string expression;
            bool is_record = false;
            if (!observable_field_dep(component, module, dep, expression, is_record, error)) {
                return false;
            }
            writer.line("hash = tessera::ui::effect_hash(hash, " +
                        (is_record ? "hash_value(" + expression + ")" : expression) + ");");
            continue;
        }
        std::string member;
        std::string type;
        bool is_record = false;
        if (!dep_member(component, module, dep, member, type, is_record, error)) {
            return false;
        }
        // A record folds its generated field-wise hash in as a 64-bit value; every other type uses
        // the scalar/list overload directly.
        writer.line("hash = tessera::ui::effect_hash(hash, " +
                    (is_record ? "hash_value(component." + member + ")" : "component." + member) +
                    ");");
    }
    writer.line("return hash;");
    --writer.indent;
    writer.line("}");
    return true;
}

} // namespace

bool emit_lifecycle(const ir::Component& component, const ir::IrModule& module,
                    const std::vector<const ir::Binding*>& bindings,
                    const std::vector<ComponentInstance>& instances, const DynamicPlan& plan,
                    const std::vector<ControlledInput>& controlled_inputs, bool has_image_loads,
                    CppWriter& writer, std::string& error) {
    const bool item_instances = plan_has_item_instances(plan);
    // A lazy branch joins the owner's lifecycle when it is built, so the owner keeps its flags.
    const bool owner_flags = item_instances || plan.has_lazy_branches();
    const auto static_instances = [&]() {
        std::vector<const ComponentInstance*> result;
        for (const ComponentInstance& instance : instances) {
            if (!instance.in_template()) {
                result.push_back(&instance);
            }
        }
        return result;
    }();
    const auto instance_calls = [&](std::string_view method, bool reverse) {
        // An unbuilt lazy instance has no nodes to mount or unmount.
        const auto call = [&](const ComponentInstance& instance, const std::string& text) {
            if (instance.lazy) {
                writer.line("if (" + branch_member(instance.ordinal, "built_") + ") { " + text +
                            " }");
                return;
            }
            writer.line(text);
        };
        if (reverse) {
            for (std::size_t i = static_instances.size(); i-- > 0;) {
                call(*static_instances[i], instance_member(static_instances[i]->ordinal) + "." +
                                               std::string(method) + "();");
            }
            return;
        }
        for (const ComponentInstance* instance : static_instances) {
            if (method == "mount" && instance->services) {
                call(*instance, "tessera::appfw::mount_child(" +
                                    instance_member(instance->ordinal) + ", mount_context_);");
                continue;
            }
            call(*instance, instance_member(instance->ordinal) + "." + std::string(method) + "();");
        }
    };
    // Live per-item instances mount/unmount/update with their owner; `mounted_` is the owner's flag
    // so an item created later mounts immediately (docs/design/compiler-node-state.md section 3).
    const auto item_calls = [&](std::string_view method, bool reverse) {
        if (item_instances) {
            emit_item_instance_calls(writer, plan, method, {}, reverse, nullptr, &instances);
        }
    };
    // A hand call of update() evaluates every binding (ADR-056 decision 7); the scheduler runs
    // flush_update(), which evaluates only the dirty ones. Its top re-evaluates behavior options
    // (#1527) and runs an image load outcome's handler (#1358, ADR-098), never mid-paint; each line
    // is emitted only for a component that needs it, so every other base keeps its bytes.
    const auto dispatch_image_loads = [&]() {
        emit_behavior_option_update_call(writer, component);
        if (has_image_loads) {
            writer.line("dispatch_image_loads();");
        }
    };
    // Closes the member being emitted and leaves one blank line before the next.
    const auto end_member = [&]() {
        writer.close("");
        writer.line("");
    };
    const auto hand_update = [&]() {
        writer.open("void " + component.name + "::update()");
        writer.line("mark_all_dirty();");
        writer.line("flush_update();");
        end_member();
    };
    const auto mount_items = [&]() {
        if (!owner_flags) {
            return;
        }
        item_calls("mount", false);
        writer.line("mounted_ = true;");
    };
    // The context mount(context) kept for later items (#1216) must not outlive the mount.
    const auto clear_context = [&]() {
        if (forwards_services(instances)) {
            writer.line("mount_context_ = nullptr;");
        }
    };
    const auto unmount_items = [&]() {
        if (!owner_flags) {
            return;
        }
        writer.line("mounted_ = false;");
        item_calls("unmount", true);
    };
    // A controlled field's runtime registers itself on its node (issue #1273); unmount drops the
    // reverse pointer so a node that outlives the component never names a destroyed runtime.
    const auto detach_text_inputs = [&]() {
        for (const ControlledInput& input : controlled_inputs) {
            writer.line("this->" + input.runtime_member + ".detach();");
        }
    };
    if (component.effects.empty()) {
        writer.line("");
        if (static_instances.empty() && !item_instances && !uses_mount_services(component) &&
            plan.overlays.empty() && !has_async_handlers(component)) {
            writer.line("void " + component.name + "::mount() {}");
            writer.line("");
            writer.line("void " + component.name + "::update_effects() {}");
            writer.line("");
            if (controlled_inputs.empty()) {
                writer.line("void " + component.name + "::unmount() {}");
            } else {
                writer.open("void " + component.name + "::unmount()");
                detach_text_inputs();
                writer.close("");
            }
            writer.line("");
            hand_update();
            writer.open("void " + component.name + "::flush_update()");
            dispatch_image_loads();
            emit_resource_sync_line(writer, component);
            writer.line("update_effects();");
            writer.line("apply_state();");
            end_member();
            return true;
        }
        writer.open("void " + component.name + "::mount()");
        instance_calls("mount", false);
        mount_items();
        emit_observable_mount(writer, component, module);
        if (!emit_overlay_mount(writer, component, bindings, plan, error)) {
            return false;
        }
        end_member();
        writer.open("void " + component.name + "::update_effects()");
        end_member();
        writer.open("void " + component.name + "::unmount()");
        emit_overlay_unmount(writer, plan);
        emit_observable_unmount(writer, component);
        emit_async_handler_cancels(writer, component);
        unmount_items();
        instance_calls("unmount", true);
        detach_text_inputs();
        clear_context();
        end_member();
        hand_update();
        writer.open("void " + component.name + "::flush_update()");
        dispatch_image_loads();
        emit_resource_sync_line(writer, component);
        writer.line("update_effects();");
        writer.line("apply_state();");
        end_member();
        return true;
    }

    writer.line("namespace {");
    ++writer.indent;
    for (std::size_t i = 0; i < component.effects.size(); ++i) {
        if (!emit_dep_hash(writer, component, module, i, component.effects[i], error)) {
            return false;
        }
        writer.line("");
    }
    --writer.indent;
    writer.line("} // namespace");
    writer.line("");

    writer.open("void " + component.name + "::mount()");
    writer.line("update_effects();");
    instance_calls("mount", false);
    mount_items();
    emit_observable_mount(writer, component, module);
    if (!emit_overlay_mount(writer, component, bindings, plan, error)) {
        return false;
    }
    end_member();

    writer.open("void " + component.name + "::update_effects()");
    for (std::size_t i = 0; i < component.effects.size(); ++i) {
        const ir::Effect& effect = component.effects[i];
        const std::string state = effect_state_name(effect.id);
        // An inline handler (#1228) is the component's own generated member; a native one is the
        // developer's, reached through its `bind::` thunk.
        const bool inline_handler = effect.handler.rfind("handler::", 0) == 0;
        const ir::Binding* handler =
            inline_handler ? nullptr : find_binding(bindings, effect.handler);
        if (handler == nullptr && !inline_handler) {
            return fail(error, "effect `" + effect.id + "` names unknown handler `" +
                                   effect.handler + "`");
        }
        const std::string hash = "dep_hash_" + std::to_string(i) + "(*this)";
        writer.line("// " + effect.id + " (" + effect.handler +
                    (effect.cleanup.empty() ? "" : ", " + effect.cleanup) + ")");
        // ADR-104: the timers an effect started end with the run that started them, so a changed
        // dependency cancels them before the effect starts them again.
        const std::vector<std::string> disarms = effect_teardown_lines(component, effect);
        if (!effect.cleanup.empty() || !disarms.empty()) {
            std::string call;
            if (!effect.cleanup.empty() && !cleanup_call(bindings, effect, call, error)) {
                return false;
            }
            emit_effect_teardown(writer, state + ".active && " + state + ".deps_hash != " + hash,
                                 state, call, disarms);
        }
        writer.line("if (tessera::ui::effect_needs_run(" + state + ", " + hash + ")) {");
        ++writer.indent;
        if (effect.async) {
            // ADR-104 decision 2: the run is a task under the host; nothing runs inline.
            for (const std::string& line : async_start_lines(effect)) {
                writer.line(line);
            }
        } else {
            writer.line(inline_handler ? method_name(effect.handler) + "(tessera::ui::Event{});"
                                       : handler->region + "();");
        }
        --writer.indent;
        writer.line("}");
    }
    writer.line("apply_state();");
    end_member();

    hand_update();
    writer.open("void " + component.name + "::flush_update()");
    dispatch_image_loads();
    emit_resource_sync_line(writer, component);
    writer.line("update_effects();");
    writer.line("apply_state();");
    end_member();

    writer.open("void " + component.name + "::unmount()");
    emit_overlay_unmount(writer, plan);
    emit_observable_unmount(writer, component);
    emit_async_handler_cancels(writer, component);
    for (std::size_t i = component.effects.size(); i-- > 0;) {
        const ir::Effect& effect = component.effects[i];
        const std::string state = effect_state_name(effect.id);
        const std::vector<std::string> disarms = effect_teardown_lines(component, effect);
        if (effect.cleanup.empty() && disarms.empty()) {
            writer.line("tessera::ui::effect_mark_cleaned(" + state + ");");
            continue;
        }
        std::string call;
        if (!effect.cleanup.empty() && !cleanup_call(bindings, effect, call, error)) {
            return false;
        }
        emit_effect_teardown(writer, state + ".active", state, call, disarms);
    }
    unmount_items();
    instance_calls("unmount", true);
    detach_text_inputs();
    clear_context();
    end_member();
    return true;
}

} // namespace tessera::compiler::codegen::internal
