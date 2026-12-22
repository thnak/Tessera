// SPDX-License-Identifier: MIT

// Component lifecycle emission (docs/design/compiler.md section 11): mount/update_effects/unmount
// and the ref-target assignment the generated build() performs. The `useEffect` deps-hash helpers
// are in emit_effect_deps.cpp.

#include "core/emit_common.hpp"
#include "emit_effect_deps.hpp"
#include "emit_lifecycle.hpp"
#include "hooks/emit_async_effects.hpp"
#include "hooks/emit_behavior_options.hpp"
#include "hooks/emit_control.hpp"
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
        emit_view_transition_unmount(writer, component);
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
    // The effects of one pass all read what this pass started from, as in React: a value one of
    // them sets wakes the others in the next pass, which its handler schedules. A single effect
    // needs no batch of its own.
    const bool effect_batch = component.effects.size() > 1;
    if (effect_batch) {
        writer.line("{");
        ++writer.indent;
        writer.line("const tessera::ui::StateBatch tessera_batch;");
    }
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
            for (const std::string& line : async_start_lines(component, effect)) {
                writer.line(line);
            }
        } else {
            writer.line(inline_handler ? method_name(effect.handler) + "(tessera::ui::Event{});"
                                       : handler->region + "();");
        }
        --writer.indent;
        writer.line("}");
    }
    if (effect_batch) {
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
    emit_view_transition_unmount(writer, component);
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
