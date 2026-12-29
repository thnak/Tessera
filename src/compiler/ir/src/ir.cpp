// SPDX-License-Identifier: MIT

#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/node.hpp"

#include <algorithm>
#include <utility>

namespace tessera::compiler::ir {

std::string_view node_kind_name(NodeKind kind) {
    switch (kind) {
    case NodeKind::View:
        return "View";
    case NodeKind::Text:
        return "Text";
    case NodeKind::Button:
        return "Button";
    case NodeKind::TextInput:
        return "TextInput";
    case NodeKind::TextArea:
        return "TextArea";
    case NodeKind::Image:
        return "Image";
    case NodeKind::Path:
        return "Path";
    case NodeKind::Scroll:
        return "Scroll";
    case NodeKind::Spacer:
        return "Spacer";
    case NodeKind::VirtualList:
        return "VirtualList";
    case NodeKind::VirtualGrid:
        return "VirtualGrid";
    case NodeKind::ErrorBoundary:
        return "ErrorBoundary";
    case NodeKind::Suspense:
        return "Suspense";
    case NodeKind::Overlay:
        return "Overlay";
    case NodeKind::CustomElement:
        return "CustomElement";
    case NodeKind::Component:
        return "Component";
    case NodeKind::Slot:
        return "Slot";
    case NodeKind::Stage:
        return "Stage";
    case NodeKind::Stage3D:
        return "Stage3D";
    case NodeKind::Fragment:
        return "Fragment";
    case NodeKind::FlowFigure:
        return "FlowFigure";
    case NodeKind::FlowFigureItem:
        return "FlowFigureItem";
    case NodeKind::Canvas:
        return "Canvas";
    case NodeKind::Video:
        return "Video";
    case NodeKind::AudioPlayer:
        return "AudioPlayer";
    case NodeKind::Markdown:
        return "Markdown";
    case NodeKind::Dynamic:
        return "Dynamic";
    case NodeKind::Lottie:
        return "Lottie";
    }
    return "";
}

std::string_view binding_kind_name(BindingKind kind) {
    switch (kind) {
    case BindingKind::State:
        return "state";
    case BindingKind::Effect:
        return "effect";
    case BindingKind::Ref:
        return "ref";
    case BindingKind::Animated:
        return "animated";
    case BindingKind::Event:
        return "event";
    case BindingKind::Logic:
        return "logic";
    }
    return "";
}

namespace {

ExprPtr make_expr(ExprKind kind) {
    auto expr = std::make_unique<Expr>();
    expr->kind = kind;
    return expr;
}

} // namespace

ExprPtr make_literal(LiteralValue value) {
    auto expr = make_expr(ExprKind::Literal);
    expr->literal = std::move(value);
    return expr;
}

ExprPtr make_ref(std::string id) {
    auto expr = make_expr(ExprKind::Ref);
    expr->id = std::move(id);
    return expr;
}

ExprPtr make_binary(std::string op, ExprPtr left, ExprPtr right) {
    auto expr = make_expr(ExprKind::Binary);
    expr->op = std::move(op);
    expr->operands.push_back(std::move(left));
    expr->operands.push_back(std::move(right));
    return expr;
}

ExprPtr make_unary(std::string op, ExprPtr value) {
    auto expr = make_expr(ExprKind::Unary);
    expr->op = std::move(op);
    expr->operands.push_back(std::move(value));
    return expr;
}

ExprPtr make_conditional(ExprPtr test, ExprPtr then_value, ExprPtr else_value) {
    auto expr = make_expr(ExprKind::Conditional);
    expr->operands.push_back(std::move(test));
    expr->operands.push_back(std::move(then_value));
    expr->operands.push_back(std::move(else_value));
    return expr;
}

ExprPtr make_call(std::string callee, std::vector<ExprPtr> args) {
    auto expr = make_expr(ExprKind::Call);
    expr->id = std::move(callee);
    expr->operands = std::move(args);
    return expr;
}

ExprPtr make_template(std::vector<TemplatePart> parts) {
    auto expr = make_expr(ExprKind::Template);
    expr->parts = std::move(parts);
    return expr;
}

ExprPtr make_array(std::vector<ExprPtr> elements) {
    auto expr = make_expr(ExprKind::Array);
    expr->operands = std::move(elements);
    return expr;
}

ExprPtr make_record(std::string type, std::vector<RecordField> fields) {
    auto expr = make_expr(ExprKind::Record);
    expr->type = std::move(type);
    expr->fields = std::move(fields);
    return expr;
}

ExprPtr make_optional_field(ExprPtr base, std::string field) {
    auto expr = make_expr(ExprKind::OptionalField);
    expr->id = std::move(field);
    expr->operands.push_back(std::move(base));
    return expr;
}

ExprPtr make_coalesce(ExprPtr value, ExprPtr fallback) {
    auto expr = make_expr(ExprKind::Coalesce);
    expr->operands.push_back(std::move(value));
    expr->operands.push_back(std::move(fallback));
    return expr;
}

ExprPtr make_message(std::string id, std::vector<RecordField> arguments) {
    auto expr = make_expr(ExprKind::Message);
    expr->id = std::move(id);
    expr->fields = std::move(arguments);
    return expr;
}

ExprPtr make_list_filter(ExprPtr list, std::string item, ExprPtr predicate) {
    auto expr = make_expr(ExprKind::ListFilter);
    expr->id = std::move(item);
    expr->operands.push_back(std::move(list));
    expr->operands.push_back(std::move(predicate));
    return expr;
}

ExprPtr make_list_slice(ExprPtr list, std::vector<ExprPtr> bounds) {
    auto expr = make_expr(ExprKind::ListSlice);
    expr->operands.push_back(std::move(list));
    for (ExprPtr& bound : bounds) {
        expr->operands.push_back(std::move(bound));
    }
    return expr;
}

ExprPtr make_record_update(std::string type, std::string base, std::vector<RecordField> fields) {
    auto expr = make_expr(ExprKind::RecordUpdate);
    expr->type = std::move(type);
    expr->id = std::move(base);
    expr->fields = std::move(fields);
    return expr;
}

ExprPtr make_list_concat(std::vector<ExprPtr> parts) {
    auto expr = make_expr(ExprKind::ListConcat);
    expr->operands = std::move(parts);
    return expr;
}

ExprPtr make_list_sort(ExprPtr list, std::string mode, std::string item, std::string other,
                       ExprPtr value) {
    auto expr = make_expr(ExprKind::ListSort);
    expr->op = std::move(mode);
    expr->id = std::move(item);
    expr->id2 = std::move(other);
    expr->operands.push_back(std::move(list));
    if (value) {
        expr->operands.push_back(std::move(value));
    }
    return expr;
}

ExprPtr make_list_index(ExprPtr list, ExprPtr index, ExprPtr fallback, std::string path) {
    auto expr = make_expr(ExprKind::ListIndex);
    expr->id = std::move(path);
    expr->operands.push_back(std::move(list));
    expr->operands.push_back(std::move(index));
    expr->operands.push_back(std::move(fallback));
    return expr;
}

ExprPtr make_list_map(ExprPtr list, std::string item, std::string index, ExprPtr value) {
    auto expr = make_expr(ExprKind::ListMap);
    expr->id = std::move(item);
    expr->id2 = std::move(index);
    expr->operands.push_back(std::move(list));
    expr->operands.push_back(std::move(value));
    return expr;
}

ExprPtr make_handler_ref(std::string id, std::string type) {
    auto expr = make_expr(ExprKind::HandlerRef);
    expr->id = std::move(id);
    expr->type = std::move(type);
    return expr;
}

ExprPtr make_list_reduce(ExprPtr list, std::string acc, std::string item, ExprPtr initial,
                         ExprPtr value) {
    auto expr = make_expr(ExprKind::ListReduce);
    expr->id = std::move(acc);
    expr->id2 = std::move(item);
    expr->operands.push_back(std::move(list));
    expr->operands.push_back(std::move(initial));
    expr->operands.push_back(std::move(value));
    return expr;
}

ExprPtr make_list_find_index(ExprPtr list, std::string item, std::string index, ExprPtr predicate) {
    auto expr = make_expr(ExprKind::ListFindIndex);
    expr->id = std::move(item);
    expr->id2 = std::move(index);
    expr->operands.push_back(std::move(list));
    expr->operands.push_back(std::move(predicate));
    return expr;
}

ExprPtr make_type_guard(std::string param, ExprPtr value, ExprPtr predicate) {
    auto expr = make_expr(ExprKind::TypeGuard);
    expr->id = std::move(param);
    expr->operands.push_back(std::move(value));
    expr->operands.push_back(std::move(predicate));
    return expr;
}

ExprPtr make_check_cast(std::string type, ExprPtr value) {
    auto expr = make_expr(ExprKind::CheckCast);
    expr->type = std::move(type);
    expr->operands.push_back(std::move(value));
    return expr;
}

ExprPtr make_lambda(std::vector<std::string> params, ExprPtr body) {
    auto expr = make_expr(ExprKind::Lambda);
    expr->params = std::move(params);
    expr->operands.push_back(std::move(body));
    return expr;
}

ExprPtr make_invoke(ExprPtr callee, std::vector<ExprPtr> args) {
    auto expr = make_expr(ExprKind::Invoke);
    expr->operands.push_back(std::move(callee));
    for (ExprPtr& arg : args) {
        expr->operands.push_back(std::move(arg));
    }
    return expr;
}

ExprPtr make_component_ref(std::string id) {
    auto expr = make_expr(ExprKind::ComponentRef);
    expr->id = std::move(id);
    return expr;
}

ExprPtr make_element(std::shared_ptr<Node> element) {
    auto expr = make_expr(ExprKind::Element);
    expr->element = std::move(element);
    return expr;
}

namespace {

// Whether every leaf of `expr` is a literal, so a row of it never changes.
bool is_constant_value(const Expr& expr) {
    if (expr.kind == ExprKind::Literal) {
        return true;
    }
    if (expr.kind == ExprKind::Record) {
        return std::ranges::all_of(expr.fields, [](const RecordField& field) {
            return field.value != nullptr && is_constant_value(*field.value);
        });
    }
    return expr.kind == ExprKind::Array &&
           std::ranges::all_of(expr.operands, [](const ExprPtr& operand) {
               return operand != nullptr && is_constant_value(*operand);
           });
}

} // namespace

std::string_view constant_list_element(const Expr& expr) {
    std::string_view element;
    if (expr.kind != ExprKind::Array) {
        return element;
    }
    for (const ExprPtr& operand : expr.operands) {
        if (!operand || !is_constant_value(*operand) || operand->kind == ExprKind::Array) {
            return {};
        }
        std::string_view type;
        if (operand->kind == ExprKind::Record) {
            type = operand->type;
        } else if (std::holds_alternative<std::string>(operand->literal)) {
            type = "string";
        } else if (std::holds_alternative<bool>(operand->literal)) {
            type = "bool";
        } else if (std::holds_alternative<std::int64_t>(operand->literal)) {
            type = "int";
        } else if (std::holds_alternative<double>(operand->literal)) {
            type = "double";
        }
        if (type.empty() || (!element.empty() && element != type)) {
            return {};
        }
        element = type;
    }
    return element;
}

bool is_list_source(const Expr& expr) {
    switch (expr.kind) {
    case ExprKind::Ref:
        return true;
    case ExprKind::Array:
        return !constant_list_element(expr).empty();
    case ExprKind::ListFilter:
        // `list.filter(item => <bool>)`: operand 0 is the list; a malformed operand count is the
        // validator's error, not a different source rule.
        return expr.operands.size() == 2 && expr.operands[0] != nullptr &&
               is_list_source(*expr.operands[0]);
    case ExprKind::ListSlice:
        return !expr.operands.empty() && expr.operands[0] != nullptr &&
               is_list_source(*expr.operands[0]);
    case ExprKind::ListSort:
        return !expr.operands.empty() && expr.operands[0] != nullptr &&
               is_list_source(*expr.operands[0]);
    case ExprKind::ListMap:
        // Issue #1533: operand 0 is the list; the element type changes, so a loop over a mapped
        // list reads the map expression's type (codegen), not the innermost ref's.
        return expr.operands.size() == 2 && expr.operands[0] != nullptr &&
               is_list_source(*expr.operands[0]);
    case ExprKind::ListConcat:
        // Issue #1533: `[...rows, extra]` as a loop source keeps the element type of its first
        // part, which must itself be an allowed source. A leading array (an element, or a constant
        // list) types the loop only when every part is a constant list of that same type.
        if (expr.operands.empty() || expr.operands[0] == nullptr) {
            return false;
        }
        if (expr.operands[0]->kind == ExprKind::Array) {
            const std::string_view type = constant_list_element(*expr.operands[0]);
            return !type.empty() && std::ranges::all_of(expr.operands, [type](const ExprPtr& part) {
                return part && constant_list_element(*part) == type;
            });
        }
        return is_list_source(*expr.operands[0]);
    case ExprKind::Call:
        // Issue #1533: `Object.keys(map)`, `Object.values(map)` and `new Set(list)` produce lists
        // a loop can walk. The keys of a map are strings; the values keep the map's element type;
        // a Set is the unique list of its source.
        if (expr.id == "mapKeys" || expr.id == "mapValues") {
            return expr.operands.size() == 1 && expr.operands[0] != nullptr;
        }
        if (expr.id == "unique") {
            return expr.operands.size() == 1 && expr.operands[0] != nullptr &&
                   is_list_source(*expr.operands[0]);
        }
        // ADR-140 section 3.3: the interpreted tier lowers the standard library's array methods to
        // canonical `Call` names (`arraySlice` for `.slice`, `arrayFilter` for `.filter`, ...). A
        // loop source is the same list expression whichever tier spelled it, so the list-returning
        // calls are sources exactly as their IR-shaped counterparts are. `arrayMap`/`arrayFlatMap`
        // change the element type (the walk reads the call's declared type, as it does for
        // `ListMap`); `stringSplit` and `arrayFrom` produce a list from a non-list receiver.
        if (expr.id == "arraySlice" || expr.id == "arrayFilter" || expr.id == "arraySort" ||
            expr.id == "arrayMap" || expr.id == "arrayFlatMap" || expr.id == "arrayFlat" ||
            expr.id == "arrayReversed" || expr.id == "arrayToSpliced" || expr.id == "arrayPush" ||
            expr.id == "arrayWith") {
            return !expr.operands.empty() && expr.operands[0] != nullptr &&
                   is_list_source(*expr.operands[0]);
        }
        if (expr.id == "valueConcat") {
            return !expr.operands.empty() && expr.operands[0] != nullptr &&
                   is_list_source(*expr.operands[0]);
        }
        if (expr.id == "stringSplit" || expr.id == "arrayFrom") {
            return !expr.operands.empty() && expr.operands[0] != nullptr;
        }
        return false;
    default:
        return false;
    }
}

const Expr* list_source_ref(const Expr& expr) {
    const Expr* current = &expr;
    while (current != nullptr && current->kind != ExprKind::Ref) {
        if (current->kind == ExprKind::Call) {
            // The calls that keep their operand's element type keep its innermost list ref; a call
            // that changes the element type (`arrayMap`, `arrayFlatMap`, `mapKeys`, `mapValues`) or
            // builds a list from a non-list (`stringSplit`, `arrayFrom`) has none.
            const bool keeps_element =
                current->id == "unique" || current->id == "arrayFilter" ||
                current->id == "arraySlice" || current->id == "arraySort" ||
                current->id == "arrayFlat" || current->id == "arrayReversed" ||
                current->id == "arrayToSpliced" || current->id == "arrayPush" ||
                current->id == "arrayWith" || current->id == "valueConcat";
            if (!keeps_element || current->operands.empty() || current->operands[0] == nullptr) {
                return nullptr;
            }
            current = current->operands[0].get();
            continue;
        }
        if (!is_list_source(*current) || current->operands.empty()) {
            return nullptr;
        }
        current = current->operands[0].get();
    }
    return current;
}

TemplatePart text_part(std::string text) {
    return TemplatePart{std::move(text), nullptr};
}

TemplatePart expr_part(ExprPtr expr) {
    return TemplatePart{{}, std::move(expr)};
}

// The one recursive destruction of an Expr tree (issue #1893 build-time experiment): defined here
// so the ~100 units that own an Expr call it instead of emitting their own weak copy. Component's
// destructor is recursive over nodes and actions for the same reason.
Expr::~Expr() = default;
Component::~Component() = default;
Node::~Node() = default;

} // namespace tessera::compiler::ir
