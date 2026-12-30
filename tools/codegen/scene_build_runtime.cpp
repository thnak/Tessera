// SPDX-License-Identifier: MIT

// ADR-140 sections 3.1 and 3.2 (#1797): the interpreted tier's runtime forms in the scene walk.
// A dynamic child expression, a JSX element value, a dynamic component tag and a function
// component are evaluated through the same evaluator and built through the same node surface as
// every static node; recursion is bounded by the component-depth budget.

#include "scene_build_internal.hpp"
#include "tessera/compiler/eval/number_text.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;
namespace ui = tessera::ui;

struct DepthGuard {
    std::size_t& depth;
    explicit DepthGuard(std::size_t& value)
        : depth(value) {
        ++depth;
    }
    ~DepthGuard() {
        --depth;
    }
    DepthGuard(const DepthGuard&) = delete;
    DepthGuard& operator=(const DepthGuard&) = delete;
};

bool value_text(const eval::Value& value, std::string& out) {
    if (const std::string* text = value.as_string()) {
        out = *text;
        return true;
    }
    if (const std::int32_t* whole = value.as_int()) {
        out = eval::int_text(*whole);
        return true;
    }
    if (const double* number = value.as_float()) {
        out = eval::float_text(*number);
        return true;
    }
    if (const bool* flag = value.as_bool()) {
        out = *flag ? "true" : "false";
        return true;
    }
    return false;
}

} // namespace

bool Builder::build_scalar_child(const eval::Value& value, ui::Node& parent) {
    std::string text;
    if (!value_text(value, text)) {
        return fail("TESSERA_IR_EVAL_TYPE: a dynamic child evaluated to " +
                    std::string(eval::type_name(value)) + ", which is not an element or text");
    }
    if (++result_.nodes > max_nodes_) {
        return fail("the tree has more nodes than the preview allows (" +
                    std::to_string(max_nodes_) + ")");
    }
    auto created = std::make_unique<ui::Node>(next_node_id_++);
    ui::Node& scene = parent.add_child(std::move(created));
    scene.set_element_kind("Text");
    ui::PaintData paint;
    paint.kind = ui::PaintKind::Text;
    paint.text = std::move(text);
    scene.set_paint_data(std::move(paint));
    return true;
}

bool Builder::build_dynamic_node(const ir::Node& node, ui::Node& parent, std::size_t depth) {
    if (!node.dynamic_expr) {
        return fail("TESSERA_IR_EVAL_MALFORMED: a Dynamic node (`" + node.id +
                    "`) has no expression");
    }
    evaluator_.reset_steps();
    auto value = evaluator_.evaluate(*node.dynamic_expr, *scope_);
    if (!value) {
        result_.error =
            "dynamic child `" + node.id + "`: " + value.error().code + ": " + value.error().message;
        return tolerate();
    }
    if (const eval::ElementValue* element = value->as_element()) {
        return build_element_value(*element, parent, depth);
    }
    if (value->is_null() || value->as_bool() != nullptr) {
        return true; // null, false and true render nothing in React
    }
    if (value->as_string() != nullptr || value->is_number()) {
        return build_scalar_child(*value, parent);
    }
    return fail("TESSERA_IR_EVAL_TYPE: dynamic child `" + node.id + "` evaluated to " +
                std::string(eval::type_name(*value)) + ", which is not an element or text");
}

bool Builder::build_element_value(const eval::ElementValue& element, ui::Node& parent,
                                  std::size_t depth) {
    if (element.node == nullptr) {
        return fail("TESSERA_IR_EVAL_MALFORMED: an element value has no node template");
    }
    eval::Scope element_scope;
    element_scope.reserve(element.captured.size());
    for (const auto& [name, value] : element.captured) {
        element_scope.insert_or_assign(name, value);
    }
    const Context saved = capture();
    const std::string occurrence = "~" + std::to_string(++dynamic_occurrence_);
    loop_path_ += occurrence;
    scope_ = &element_scope;
    loop_depth_ = 0;
    component_refs_ = nullptr;
    bool built = false;
    if (element.node->kind == ir::NodeKind::Fragment) {
        built = build_children(*element.node, parent, depth);
    } else {
        built = build_node_form(*element.node, parent, depth);
    }
    apply(saved);
    return built;
}

bool Builder::evaluate_spread_props(const ir::Node& node, std::map<std::string, eval::Value>& out) {
    for (const ir::ExprPtr& spread : node.spread_props) {
        if (!spread) {
            return fail("TESSERA_IR_EVAL_MALFORMED: a spread prop of `" + node.id +
                        "` has no expression");
        }
        evaluator_.reset_steps();
        auto value = evaluator_.evaluate(*spread, *scope_);
        if (!value) {
            result_.error = "spread prop of `" + node.id + "`: " + value.error().code + ": " +
                            value.error().message;
            if (!tolerate()) {
                return false;
            }
            continue;
        }
        if (const eval::Record* record = value->as_record()) {
            for (const eval::RecordField& field : record->fields) {
                out.insert_or_assign(field.name, field.value);
            }
            continue;
        }
        if (const eval::MapValue* map = value->as_map()) {
            for (const auto& [key, item] : map->entries) {
                out.insert_or_assign(key, item);
            }
            continue;
        }
        if (const eval::JsonValue* json = value->as_json();
            json != nullptr && json->kind == eval::JsonValue::Kind::Object) {
            for (const auto& [key, item] : json->members) {
                out.insert_or_assign(key, item);
            }
            continue;
        }
        return fail("TESSERA_IR_EVAL_TYPE: spread prop of `" + node.id +
                    "` expects a record, got " + std::string(eval::type_name(*value)));
    }
    return true;
}

bool Builder::build_function_component(const ir::Node& node, ui::Node& host,
                                       const eval::FunctionValue& function, std::size_t depth) {
    if (component_depth_ >= max_depth_) {
        return fail("TESSERA_IR_EVAL_DEPTH: component recursion exceeded the depth budget (" +
                    std::to_string(max_depth_) + ")");
    }
    const DepthGuard depth_guard(component_depth_);
    std::map<std::string, eval::Value> fields;
    if (!evaluate_spread_props(node, fields)) {
        return false;
    }
    for (const auto& [name, expr] : node.props) {
        if (!expr) {
            continue;
        }
        evaluator_.reset_steps();
        auto value = evaluator_.evaluate(*expr, *scope_);
        if (!value) {
            return fail("prop `" + name + "` of function component `" + node.id +
                        "`: " + value.error().code + ": " + value.error().message);
        }
        fields.insert_or_assign(name, std::move(*value));
    }
    eval::Record props;
    props.type = "Props";
    props.fields.reserve(fields.size());
    for (auto& [name, value] : fields) {
        props.fields.push_back(eval::RecordField{name, std::move(value)});
    }
    std::vector<eval::Value> args;
    if (function.params.size() == 1) {
        args.push_back(eval::Value::of_record(std::move(props)));
    } else if (function.params.empty()) {
        // A parameterless function component ignores its props.
    } else {
        return fail("TESSERA_IR_EVAL_ARITY: function component `" + node.id + "` takes " +
                    std::to_string(function.params.size()) +
                    " parameters; a component receives at most one props object");
    }
    auto result = evaluator_.apply_function(function, args, depth);
    if (!result) {
        return fail("function component `" + node.id + "`: " + result.error().code + ": " +
                    result.error().message);
    }
    if (const eval::ElementValue* element = result->as_element()) {
        return build_element_value(*element, host, depth + 1);
    }
    if (result->is_null() || result->as_bool() != nullptr) {
        return true;
    }
    if (result->as_string() != nullptr || result->is_number()) {
        return build_scalar_child(*result, host);
    }
    if (result->as_list() != nullptr) {
        for (const eval::Value& item : *result->as_list()) {
            if (const eval::ElementValue* element = item.as_element()) {
                if (!build_element_value(*element, host, depth + 1)) {
                    return false;
                }
            } else if (item.is_null() || item.as_bool() != nullptr) {
                continue;
            } else if (!build_scalar_child(item, host)) {
                return false;
            }
        }
        return true;
    }
    return fail("TESSERA_IR_EVAL_TYPE: function component `" + node.id + "` returned " +
                std::string(eval::type_name(*result)) +
                ", which is not an element, text or list of elements");
}

bool Builder::resolve_dynamic_component(const ir::Node& node, ui::Node& host, std::size_t depth,
                                        const ir::Component*& callee) {
    callee = nullptr;
    if (!node.component_expr) {
        return true;
    }
    evaluator_.reset_steps();
    auto value = evaluator_.evaluate(*node.component_expr, *scope_);
    if (!value) {
        result_.error = "component expression of `" + node.id + "`: " + value.error().code + ": " +
                        value.error().message;
        return tolerate();
    }
    if (const eval::FunctionValue* function = value->as_function()) {
        if (function->component != nullptr) {
            callee = function->component;
            return true;
        }
        if (function->body != nullptr) {
            return build_function_component(node, host, *function, depth);
        }
        return fail("TESSERA_IR_EVAL_TYPE: dynamic component `" + node.id +
                    "` evaluated to an empty function value");
    }
    if (const eval::ElementValue* element = value->as_element()) {
        return build_element_value(*element, host, depth + 1);
    }
    return fail("TESSERA_IR_EVAL_TYPE: dynamic component `" + node.id + "` evaluated to " +
                std::string(eval::type_name(*value)) + ", expected a component function value");
}

} // namespace tessera::compiler::codegen::cli::internal
