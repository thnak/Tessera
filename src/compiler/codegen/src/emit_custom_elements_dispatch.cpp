// SPDX-License-Identifier: MIT

// Custom-event and generic-input sink dispatchers of generated `<CustomElement>` bindings (issue
// #1432). Split from emit_custom_elements_source.cpp at the 500-line hard limit.

#include "emit_custom_elements.hpp"
#include "emit_dynamic.hpp"
#include "emit_events.hpp"
#include "emit_virtual.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

std::string field_conversion(std::string_view ir_type, const std::string& field_expr) {
    if (ir_type == "bool") {
        return field_expr + ".as_bool().value_or(false)";
    }
    if (ir_type == "int") {
        return "static_cast<int>(" + field_expr + ".as_int().value_or(0))";
    }
    if (ir_type == "float") {
        return "static_cast<float>(" + field_expr + ".as_float().value_or(0.0))";
    }
    if (ir_type == "double") {
        return field_expr + ".as_float().value_or(0.0)";
    }
    if (ir_type == "string") {
        return "std::string(" + field_expr + ".as_string().value_or(std::string_view{}))";
    }
    if (ir_type == "vec2") {
        return field_expr + ".as_vec2().value_or(tessera::element::Vec2Value{})";
    }
    if (ir_type == "vec3") {
        return field_expr + ".as_vec3().value_or(tessera::element::Vec3Value{})";
    }
    if (ir_type == "vec4" || ir_type == "color") {
        return field_expr + ".as_vec4().value_or(tessera::element::Vec4Value{})";
    }
    if (ir_type == "mat4") {
        return field_expr + ".as_mat4().value_or(tessera::element::Mat4Value{})";
    }
    return {};
}

std::string inner_list_type(std::string_view ir_type, bool& is_list) {
    constexpr std::string_view kList = "list<";
    if (ir_type.size() > kList.size() + 1 && ir_type.rfind(kList, 0) == 0 &&
        ir_type.back() == '>') {
        is_list = true;
        return std::string(ir_type.substr(kList.size(), ir_type.size() - kList.size() - 1));
    }
    is_list = false;
    return std::string(ir_type);
}

bool emit_event_record(CppWriter& writer, const ir::RecordType& record, std::string& error) {
    const std::string var = "tessera_event";
    writer.line(record.name + " " + var + "{};");
    writer.line("std::size_t tessera_field = 0;");
    for (std::size_t i = 0; i < record.members.size(); ++i) {
        const ir::RecordMember& member = record.members[i];
        bool is_list = false;
        const std::string element_type = inner_list_type(member.type, is_list);
        const std::string conversion =
            field_conversion(element_type, "event.fields[tessera_field]");
        if (conversion.empty()) {
            return fail(error, "custom-element event payload field `" + member.name +
                                   "` of type `" + member.type + "` has no C++ conversion");
        }
        if (!is_list) {
            writer.line(var + "." + member.name + " = " + conversion + ";");
            writer.line("++tessera_field;");
            continue;
        }
        std::size_t mandatory_after = 0;
        for (std::size_t j = i + 1; j < record.members.size(); ++j) {
            bool later_list = false;
            (void)inner_list_type(record.members[j].type, later_list);
            mandatory_after += later_list ? 0 : 1;
        }
        writer.line("while (tessera_field + " + std::to_string(mandatory_after) +
                    " < event.fields.size()) {");
        ++writer.indent;
        writer.line(var + "." + member.name + ".push_back(" + conversion + ");");
        writer.line("++tessera_field;");
        --writer.indent;
        writer.line("}");
    }
    return true;
}

bool emit_input_record(CppWriter& writer, const ir::RecordType& record, std::string& error) {
    writer.line(record.name + " tessera_input{};");
    for (const ir::RecordMember& member : record.members) {
        std::string value;
        if (member.name == "kind") {
            value = "std::string(tessera_element_event_kind(event.event.type))";
        } else if (member.name == "x") {
            value = "event.local_x";
        } else if (member.name == "y") {
            value = "event.local_y";
        } else if (member.name == "dx") {
            value = "event.event.dx";
        } else if (member.name == "dy") {
            value = "event.event.dy";
        } else if (member.name == "partId") {
            value = "static_cast<int>(event.part_id)";
        } else if (member.name == "pointerId") {
            value = "static_cast<int>(event.event.pointer_id)";
        } else if (member.name == "button") {
            value = "static_cast<int>(event.event.button)";
        } else if (member.name == "key") {
            value = "static_cast<int>(event.event.key)";
        } else if (member.name == "text") {
            value = "tessera_element_event_text(event)";
        } else if (member.name == "repeat") {
            value = "event.event.repeat";
        } else if (member.name == "shift") {
            value =
                "tessera::ui::has_modifier(event.event.modifiers, tessera::ui::Modifier::Shift)";
        } else if (member.name == "ctrl") {
            value =
                "tessera::ui::has_modifier(event.event.modifiers, tessera::ui::Modifier::Control)";
        } else if (member.name == "alt") {
            value = "tessera::ui::has_modifier(event.event.modifiers, tessera::ui::Modifier::Alt)";
        } else if (member.name == "meta") {
            value = "tessera::ui::has_modifier(event.event.modifiers, tessera::ui::Modifier::Meta)";
        } else {
            return fail(error,
                        "generic input payload record has unknown field `" + member.name + "`");
        }
        writer.line("tessera_input." + member.name + " = " + value + ";");
    }
    return true;
}

std::string input_condition(std::string_view kind) {
    constexpr std::string_view kPointer =
        "event.event.type == tessera::ui::InputEventType::PointerDown || "
        "event.event.type == tessera::ui::InputEventType::PointerMove || "
        "event.event.type == tessera::ui::InputEventType::PointerUp || "
        "event.event.type == tessera::ui::InputEventType::PointerCancel";
    if (kind == "pointer") {
        return std::string(kPointer);
    }
    if (kind == "wheel") {
        return "event.event.type == tessera::ui::InputEventType::Wheel";
    }
    if (kind == "key") {
        return "event.event.type == tessera::ui::InputEventType::KeyDown || "
               "event.event.type == tessera::ui::InputEventType::KeyUp";
    }
    if (kind == "text") {
        return "event.event.type == tessera::ui::InputEventType::Text";
    }
    return "false"; // gamepad: the normalized input vocabulary has no gamepad event yet
}

std::string capture_prefix(const CustomElementSite& site, const CustomElementBinding& binding,
                           const std::string& record) {
    std::string prefix;
    for (std::size_t i = 0; i < binding.captures.size(); ++i) {
        prefix += record + "." + custom_element_capture_field(site.ordinal, binding.slot, i) + ", ";
    }
    return prefix;
}

const ir::RecordType* find_record_type(std::span<const ir::RecordType> records,
                                       std::string_view name) {
    for (const ir::RecordType& candidate : records) {
        if (candidate.name == name) {
            return &candidate;
        }
    }
    return nullptr;
}

} // namespace

bool emit_custom_element_custom_dispatch(CppWriter& writer, const ir::Component& component,
                                         const std::vector<CustomElementSite>& sites,
                                         const DynamicPlan& plan,
                                         std::span<const ir::RecordType> records,
                                         std::string& error) {
    writer.open("void " + component.name +
                "::dispatch_custom_element_event(tessera::ui::Node& node, "
                "const tessera::element::EmittedEvent& event)");
    for (const CustomElementSite& site : sites) {
        if (site.custom_events.empty()) {
            continue;
        }
        if (!site.in_template) {
            for (const CustomElementBinding& binding : site.custom_events) {
                writer.open("if (" + site.node_field + " == &node && event.name == " +
                            literal_text(ir::LiteralValue{binding.event_name}) + ")");
                if (binding.param_type.empty()) {
                    writer.line(binding.method + "(" + capture_prefix(site, binding, "") +
                                "tessera::ui::Event{});");
                } else {
                    const ir::RecordType* record = find_record_type(records, binding.param_type);
                    if (record == nullptr) {
                        return fail(error, "custom-element event payload record `" +
                                               binding.param_type +
                                               "` is missing from the module type table");
                    }
                    if (!emit_event_record(writer, *record, error)) {
                        return false;
                    }
                    writer.line(binding.method + "(" + capture_prefix(site, binding, "") +
                                "tessera_event);");
                }
                writer.line("return;");
                writer.close("");
            }
            continue;
        }
        const ListTemplate* list = plan.list(site.template_ordinal);
        if (list == nullptr) {
            return fail(error,
                        "custom-element site `" + site.element_id + "` has no list template");
        }
        const std::string table = item_table_prefix(*list) + "_items_";
        writer.open("for (auto& tessera_item : " + table + ")");
        writer.open("if (tessera_item." + site.node_field + " == &node)");
        for (const CustomElementBinding& binding : site.custom_events) {
            writer.open("if (event.name == " + literal_text(ir::LiteralValue{binding.event_name}) +
                        ")");
            if (binding.param_type.empty()) {
                writer.line(binding.method + "(" + capture_prefix(site, binding, "tessera_item") +
                            "tessera::ui::Event{});");
            } else {
                const ir::RecordType* record = find_record_type(records, binding.param_type);
                if (record == nullptr) {
                    return fail(error, "custom-element event payload record `" +
                                           binding.param_type +
                                           "` is missing from the module type table");
                }
                if (!emit_event_record(writer, *record, error)) {
                    return false;
                }
                writer.line(binding.method + "(" + capture_prefix(site, binding, "tessera_item") +
                            "tessera_event);");
            }
            writer.line("return;");
            writer.close("");
        }
        writer.close("");
        writer.close("");
    }
    writer.line("(void)node;");
    writer.line("(void)event;");
    writer.close("");
    writer.line("");
    return true;
}

bool emit_custom_element_input_dispatch(CppWriter& writer, const ir::Component& component,
                                        const std::vector<CustomElementSite>& sites,
                                        const DynamicPlan& plan,
                                        std::span<const ir::RecordType> records,
                                        std::string& error) {
    writer.open("void " + component.name +
                "::dispatch_input_event(tessera::ui::Node& node, "
                "const tessera::element::ElementEvent& event)");
    for (const CustomElementSite& site : sites) {
        if (site.input_events.empty()) {
            continue;
        }
        if (!site.in_template) {
            for (const CustomElementBinding& binding : site.input_events) {
                writer.open("if (" + site.node_field + " == &node && (" +
                            input_condition(binding.input_kind) + "))");
                if (binding.param_type.empty()) {
                    writer.line(binding.method + "(" + capture_prefix(site, binding, "") +
                                "tessera::ui::Event{});");
                } else {
                    const ir::RecordType* record = find_record_type(records, binding.param_type);
                    if (record == nullptr) {
                        return fail(error, "generic-input payload record `" + binding.param_type +
                                               "` is missing from the module type table");
                    }
                    if (!emit_input_record(writer, *record, error)) {
                        return false;
                    }
                    writer.line(binding.method + "(" + capture_prefix(site, binding, "") +
                                "tessera_input);");
                }
                writer.line("return;");
                writer.close("");
            }
            continue;
        }
        const ListTemplate* list = plan.list(site.template_ordinal);
        if (list == nullptr) {
            return fail(error,
                        "custom-element site `" + site.element_id + "` has no list template");
        }
        const std::string table = item_table_prefix(*list) + "_items_";
        writer.open("for (auto& tessera_item : " + table + ")");
        writer.open("if (tessera_item." + site.node_field + " == &node)");
        for (const CustomElementBinding& binding : site.input_events) {
            writer.open("if (" + input_condition(binding.input_kind) + ")");
            if (binding.param_type.empty()) {
                writer.line(binding.method + "(" + capture_prefix(site, binding, "tessera_item") +
                            "tessera::ui::Event{});");
            } else {
                const ir::RecordType* record = find_record_type(records, binding.param_type);
                if (record == nullptr) {
                    return fail(error, "generic-input payload record `" + binding.param_type +
                                           "` is missing from the module type table");
                }
                if (!emit_input_record(writer, *record, error)) {
                    return false;
                }
                writer.line(binding.method + "(" + capture_prefix(site, binding, "tessera_item") +
                            "tessera_input);");
            }
            writer.line("return;");
            writer.close("");
        }
        writer.close("");
        writer.close("");
    }
    writer.line("(void)node;");
    writer.line("(void)event;");
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal
