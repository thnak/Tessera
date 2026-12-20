// SPDX-License-Identifier: MIT

// The payload record types of custom-element events the project's TSX actually binds (issue #1432
// slice 6). A manifest event payload `{ id: int, position: vec3 }` is recorded as a declared
// record type `CustomElement_<id>_<event>` in `LoweredModule::types`, so the handler parameter
// type names a generated C++ aggregate and the IR validator checks member access like any project
// record. Only events referenced by a `<CustomElement onEvent=...>` attribute in a component's
// returned JSX become entries: creating records for every declared event would emit dead-record
// warnings for events no view uses.

#include "node_lowering_internal.hpp"
#include "tessera/compiler/lowering/custom_element.hpp"

#include <algorithm>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

using EventKey = std::pair<std::string, std::string>; // element id, manifest event name

const CustomElementSpec* find_spec(std::span<const CustomElementSpec> specs, std::string_view id) {
    for (const CustomElementSpec& spec : specs) {
        if (spec.id == id) {
            return &spec;
        }
    }
    return nullptr;
}

const CustomElementEventSpec* find_event(const CustomElementSpec& spec, std::string_view name) {
    for (const CustomElementEventSpec& event : spec.events) {
        if (event.name == name) {
            return &event;
        }
    }
    return nullptr;
}

const CustomElementEventSpec* find_handler(const CustomElementSpec& spec,
                                           std::string_view handler_name) {
    for (const CustomElementEventSpec& event : spec.events) {
        if (custom_event_handler_name(event.name) == handler_name) {
            return &event;
        }
    }
    return nullptr;
}

std::optional<std::string_view> element_literal(const jsx::JsxNode& node) {
    for (const jsx::JsxAttribute& attribute : node.attributes) {
        if (attribute.name != "element") {
            continue;
        }
        if (attribute.kind == jsx::JsxAttrKind::String) {
            return attribute.string_value;
        }
        if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr != nullptr &&
            attribute.expr->kind == jsx::ExprKind::String) {
            return attribute.expr->text;
        }
    }
    return std::nullopt;
}

void walk_jsx(const jsx::JsxNode& node, std::span<const CustomElementSpec> specs,
              std::set<EventKey>& used, bool& uses_element_event);

void walk_expr(const jsx::Expr& expr, std::span<const CustomElementSpec> specs,
               std::set<EventKey>& used, bool& uses_element_event) {
    if (expr.jsx) {
        walk_jsx(*expr.jsx, specs, used, uses_element_event);
    }
    for (const jsx::ExprPtr& operand : expr.operands) {
        if (operand) {
            walk_expr(*operand, specs, used, uses_element_event);
        }
    }
    for (const jsx::ObjectProperty& property : expr.properties) {
        if (property.value) {
            walk_expr(*property.value, specs, used, uses_element_event);
        }
    }
    if (expr.spread_base) {
        walk_expr(*expr.spread_base, specs, used, uses_element_event);
    }
    for (const jsx::ExprPtr& part : expr.spread_parts) {
        if (part) {
            walk_expr(*part, specs, used, uses_element_event);
        }
    }
    for (const jsx::ExprPtr& key : expr.computed_keys) {
        if (key) {
            walk_expr(*key, specs, used, uses_element_event);
        }
    }
}

void walk_jsx(const jsx::JsxNode& node, std::span<const CustomElementSpec> specs,
              std::set<EventKey>& used, bool& uses_element_event) {
    if (node.kind == jsx::JsxKind::Element && node.tag == "CustomElement") {
        if (const std::optional<std::string_view> id = element_literal(node)) {
            if (const CustomElementSpec* spec = find_spec(specs, *id); spec != nullptr) {
                for (const jsx::JsxAttribute& attribute : node.attributes) {
                    if (const CustomElementEventSpec* event = find_handler(*spec, attribute.name);
                        event != nullptr) {
                        used.emplace(spec->id, event->name);
                    }
                    const std::string_view input_kind = custom_input_kind(attribute.name);
                    if (!input_kind.empty() && std::find(spec->input.begin(), spec->input.end(),
                                                         input_kind) != spec->input.end()) {
                        uses_element_event = true;
                    }
                }
            }
        }
    }
    for (const jsx::JsxAttribute& attribute : node.attributes) {
        if (attribute.expr) {
            walk_expr(*attribute.expr, specs, used, uses_element_event);
        }
    }
    for (const jsx::JsxPtr& child : node.children) {
        if (child) {
            walk_jsx(*child, specs, used, uses_element_event);
        }
    }
    if (node.expr) {
        walk_expr(*node.expr, specs, used, uses_element_event);
    }
}

void append_records(const jsx::Module& module, std::span<const CustomElementSpec> specs,
                    std::set<EventKey>& used, bool& uses_element_event) {
    for (const jsx::ModuleItem& item : module.items) {
        if (item.returned) {
            walk_jsx(*item.returned, specs, used, uses_element_event);
        }
        if (item.init) {
            walk_expr(*item.init, specs, used, uses_element_event);
        }
        if (item.hook_return) {
            walk_expr(*item.hook_return, specs, used, uses_element_event);
        }
    }
}

} // namespace

std::vector<ir::RecordType>
collect_custom_element_records(std::span<const ModuleSource> sources,
                               std::span<const CustomElementSpec> specs) {
    std::set<EventKey> used;
    bool uses_element_event = false;
    for (const ModuleSource& source : sources) {
        if (source.module != nullptr) {
            append_records(*source.module, specs, used, uses_element_event);
        }
    }
    std::vector<ir::RecordType> records;
    if (uses_element_event) {
        ir::RecordType record;
        record.name = std::string(kElementEventRecordName);
        record.id = "type::" + record.name;
        record.source = ir::SourceSpan{
            .file = "ui/elements.json", .line = 1, .column = 1, .end_line = 1, .end_column = 1};
        for (const auto& [name, type] :
             {std::pair{"kind", "string"}, std::pair{"x", "float"}, std::pair{"y", "float"},
              std::pair{"dx", "float"}, std::pair{"dy", "float"}, std::pair{"partId", "int"},
              std::pair{"pointerId", "int"}, std::pair{"button", "int"}, std::pair{"key", "int"},
              std::pair{"text", "string"}, std::pair{"repeat", "bool"}, std::pair{"shift", "bool"},
              std::pair{"ctrl", "bool"}, std::pair{"alt", "bool"}, std::pair{"meta", "bool"}}) {
            record.members.push_back(ir::RecordMember{name, type, false});
        }
        records.push_back(std::move(record));
    }
    for (const EventKey& key : used) {
        const std::string& element_id = key.first;
        const std::string& event_name = key.second;
        const CustomElementSpec* spec = find_spec(specs, element_id);
        if (spec == nullptr) {
            continue;
        }
        const CustomElementEventSpec* event = find_event(*spec, event_name);
        if (event == nullptr || event->payload.empty()) {
            continue;
        }
        ir::RecordType record;
        record.name = custom_event_record_name(spec->id, event->name);
        record.id = "type::" + record.name;
        record.source = ir::SourceSpan{
            .file = "ui/elements.json", .line = 1, .column = 1, .end_line = 1, .end_column = 1};
        for (const CustomElementPayloadFieldSpec& field : event->payload) {
            record.members.push_back(
                ir::RecordMember{field.name, custom_payload_ir_type(field.type), false});
        }
        records.push_back(std::move(record));
    }
    return records;
}

std::vector<ir::RecordType> with_custom_element_records(const std::vector<ir::RecordType>& base,
                                                        std::span<const ModuleSource> sources,
                                                        std::span<const CustomElementSpec> specs) {
    std::vector<ir::RecordType> records = base;
    if (specs.empty()) {
        return records;
    }
    std::vector<ir::RecordType> event_records = collect_custom_element_records(sources, specs);
    records.insert(records.end(), std::make_move_iterator(event_records.begin()),
                   std::make_move_iterator(event_records.end()));
    std::sort(records.begin(), records.end(),
              [](const ir::RecordType& left, const ir::RecordType& right) {
                  return left.name < right.name;
              });
    return records;
}

} // namespace tessera::compiler::lowering::internal
