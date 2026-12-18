// SPDX-License-Identifier: MIT

// Issue #1199: scene-event handlers inside a list template that read the loop item and index. See
// emit_item_captures.hpp for the design. This file owns the generated adapter object type (one per
// capturing handler of a template), its static adapter function, and the per-item statements that
// create it in the item builder and refresh it in the item content pass.

#include "emit_item_captures.hpp"

#include <cstddef>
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

// The adapters of one template that carry captures, in collection order (their `capture_slot` is
// that position, which is what the item-record member names and the struct types key on).
std::vector<const EventAdapter*> template_captures(const ListTemplate& list,
                                                   const std::vector<EventAdapter>& adapters) {
    std::vector<const EventAdapter*> found;
    for (const EventAdapter& adapter : adapters) {
        if (adapter.item_capture && adapter.item_ordinal == list.ordinal) {
            found.push_back(&adapter);
        }
    }
    return found;
}

// The stored value member of one captured name: `v<index>`, so a loop name is never a C++ field
// name (a loop name may be `owner`, `node` or `item`). Index order matches `Handler::captures`,
// which is what `handler_params` prepends.
std::string capture_storage(std::size_t index) {
    return "v" + std::to_string(index);
}

// Issue #1239: the loop item root of a leaf path (`n` for `n.meta.id`).
std::string capture_root(std::string_view path) {
    return std::string(path.substr(0, path.find('.')));
}

// The C++ read of one capture from the template locals: the loop name for a whole capture, the
// item local plus the field path for a leaf (`n` + `.meta.id`). Null when the name is not a loop
// local of the template.
const LocalBinding* capture_local(const LocalBindings& locals, const HandlerCapture& capture,
                                  std::string& read) {
    if (capture.leaf_path.empty()) {
        const LocalBinding* local = find_local(locals, capture.name);
        if (local != nullptr) {
            read = local->cpp;
        }
        return local;
    }
    const std::string root = capture_root(capture.leaf_path);
    const LocalBinding* local = find_local(locals, root);
    if (local != nullptr) {
        read = local->cpp + capture.leaf_path.substr(root.size());
    }
    return local;
}

} // namespace

std::string item_capture_type(unsigned template_ordinal, unsigned slot) {
    return "HandlerCapture_" + std::to_string(template_ordinal) + "_" + std::to_string(slot);
}

std::string item_capture_field(unsigned slot) {
    return "capture_" + std::to_string(slot);
}

std::string item_capture_function(unsigned template_ordinal, unsigned slot) {
    return "item_capture_adapter_" + std::to_string(template_ordinal) + "_" + std::to_string(slot);
}

bool template_has_item_captures(const ListTemplate& list,
                                const std::vector<EventAdapter>& adapters) {
    return !template_captures(list, adapters).empty();
}

bool emit_dynamic_item_structs_with_captures(CppWriter& writer, const ir::Component& component,
                                             const std::vector<const ir::Binding*>& bindings,
                                             const std::vector<ControlledInput>& controlled_inputs,
                                             const DynamicPlan& plan,
                                             const std::vector<ComponentInstance>& instances,
                                             HandlerCaptureTable& capture_table, std::string& error,
                                             std::span<const ir::RecordType> records,
                                             std::span<const CustomElementSite> custom_elements) {
    std::vector<EventAdapter> adapters;
    unsigned ordinal = 0;
    if (!collect_event_adapters(component.root, component, bindings, controlled_inputs, ordinal,
                                adapters, error, &plan, false, records)) {
        return false;
    }
    bool has_captures = false;
    for (const EventAdapter& adapter : adapters) {
        has_captures = has_captures || adapter.item_capture;
    }
    emit_dynamic_item_structs(writer, plan, instances, has_captures ? &adapters : nullptr,
                              custom_elements);
    return collect_handler_captures(component, plan, capture_table, error, records);
}

void emit_item_capture_structs(CppWriter& writer, const std::vector<EventAdapter>& adapters) {
    for (const EventAdapter& adapter : adapters) {
        if (!adapter.item_capture) {
            continue;
        }
        writer.line("// Issue #1199: the context of a scene-event adapter of a list-template node");
        writer.line("// whose handler reads the loop names. One per item, so a click on any item");
        writer.line("// reaches that item's values; its heap address is stable across a keyed");
        writer.line("// reconcile.");
        writer.line("struct " + item_capture_type(adapter.item_ordinal, adapter.capture_slot) +
                    " {");
        ++writer.indent;
        writer.line("void* owner = nullptr; // the component: the handler method's `this`");
        for (std::size_t i = 0; i < adapter.captures.size(); ++i) {
            const HandlerCapture& capture = adapter.captures[i];
            writer.line(capture.cpp_type + " " + capture_storage(i) + "{}; // `" + capture.name +
                        "`");
        }
        --writer.indent;
        writer.line("};");
        writer.line("");
    }
}

void emit_item_capture_members(CppWriter& writer, const ListTemplate& list,
                               const std::vector<EventAdapter>& adapters) {
    for (const EventAdapter* adapter : template_captures(list, adapters)) {
        writer.line("// Issue #1199: the item-scoped adapter of `" + adapter->jsx_name +
                    "` on node::" + std::to_string(adapter->ordinal) + ". A `unique_ptr` keeps");
        writer.line("// its address stable across a keyed reconcile's move of the record.");
        writer.line("std::unique_ptr<" + item_capture_type(list.ordinal, adapter->capture_slot) +
                    "> " + item_capture_field(adapter->capture_slot) + ";");
    }
}

void emit_item_capture_adapters(CppWriter& writer, std::string_view component_name,
                                const std::vector<EventAdapter>& adapters) {
    for (const EventAdapter& adapter : adapters) {
        if (!adapter.item_capture) {
            continue;
        }
        const std::string type = item_capture_type(adapter.item_ordinal, adapter.capture_slot);
        std::string leading;
        for (std::size_t i = 0; i < adapter.captures.size(); ++i) {
            leading += "capture->" + capture_storage(i) + ", ";
        }
        writer.open("void " + item_capture_function(adapter.item_ordinal, adapter.capture_slot) +
                    "(void* context, const tessera::ui::Event& event)");
        writer.line("auto* capture = static_cast<" + type + "*>(context);");
        writer.line("auto* component = static_cast<" + std::string(component_name) +
                    "*>(capture->owner);");
        if (adapter.event_argument == "event") {
            writer.line("(void)event; // the handler takes no payload");
        }
        // The event side of the call is the adapter's own (a typed payload converter, or the plain
        // event), exactly the component-scoped adapter's `call` would use.
        if (adapter.stops) {
            writer.line(stop_clear("component"));
        }
        if (adapter.prevents) {
            writer.line(prevent_clear("component"));
        }
        writer.line("component->" + adapter.method + "(" + leading + adapter.event_argument + ");");
        if (adapter.stops) {
            writer.line(stop_readback("component"));
        }
        if (adapter.prevents) {
            writer.line(prevent_readback("component"));
        }
        writer.close("");
    }
}

bool emit_item_capture_build(CppWriter& writer, unsigned node_ordinal,
                             std::string_view node_variable, std::string_view record,
                             const std::vector<EventAdapter>& adapters, const LocalBindings& locals,
                             std::string& error) {
    for (const EventAdapter& adapter : adapters) {
        if (!adapter.item_capture || adapter.ordinal != node_ordinal) {
            continue;
        }
        const std::string field =
            std::string(record) + "." + item_capture_field(adapter.capture_slot);
        writer.line(field + " = std::make_unique<" +
                    item_capture_type(adapter.item_ordinal, adapter.capture_slot) + ">();");
        writer.line(field + "->owner = this;");
        for (std::size_t i = 0; i < adapter.captures.size(); ++i) {
            const HandlerCapture& capture = adapter.captures[i];
            std::string read;
            if (capture_local(locals, capture, read) == nullptr) {
                return fail(error, "the scene-event handler of `" + adapter.jsx_name + "` reads `" +
                                       capture.name +
                                       "`, which is not a loop name of its list template");
            }
            writer.line(field + "->" + capture_storage(i) + " = " + read + ";");
        }
        if (!node_variable.empty()) {
            writer.line(std::string(node_variable) +
                        (adapter.capture ? "->bind_capture_event(" : "->bind_event(") +
                        adapter.event_type + ", &" +
                        item_capture_function(adapter.item_ordinal, adapter.capture_slot) + ", " +
                        field + ".get());");
        }
    }
    return true;
}

bool emit_item_capture_apply(CppWriter& writer, const ListTemplate& list, std::string_view record,
                             const std::vector<EventAdapter>& adapters, const LocalBindings& locals,
                             std::string& error) {
    for (const EventAdapter* adapter : template_captures(list, adapters)) {
        const std::string field =
            std::string(record) + "." + item_capture_field(adapter->capture_slot);
        writer.line("// Issue #1199: keep `" + adapter->jsx_name + "` of node::" +
                    std::to_string(adapter->ordinal) + " reading this item's current loop values.");
        writer.open("if (" + field + ")");
        for (std::size_t i = 0; i < adapter->captures.size(); ++i) {
            const HandlerCapture& capture = adapter->captures[i];
            std::string read;
            if (capture_local(locals, capture, read) == nullptr) {
                return fail(error, "the scene-event handler of `" + adapter->jsx_name +
                                       "` reads `" + capture.name +
                                       "`, which is not a loop name of its list template");
            }
            const std::string target = field + "->" + capture_storage(i);
            // A printable, unchanged value is not copied (the guarded-assignment contract the item
            // props use); a record element assigns unconditionally. Issue #1239: a leaf capture
            // refreshes its field the same way, so a changed `n.meta.id` reaches the next click.
            if (capture.whole_record) {
                writer.line(target + " = " + read + ";");
            } else if (capture.is_index || capture.cpp_type == "std::string" ||
                       capture.cpp_type == "bool" || capture.cpp_type == "int" ||
                       capture.cpp_type == "double") {
                writer.open("if (" + target + " != " + read + ")");
                writer.line(target + " = " + read + ";");
                writer.close("");
            } else {
                writer.line(target + " = " + read + ";");
            }
        }
        writer.close("");
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
