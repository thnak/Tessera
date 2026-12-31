// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_field_array_data.hpp"
#include "shim_field_array_rows.hpp"
#include "shim_walk.hpp"

#include <algorithm>
#include <memory>
#include <set>
#include <utility>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr const char* kCode = "TESSERA_FORMS_UNSUPPORTED";

[[nodiscard]] TypePtr make_type(TypeKind kind, std::string text, const Span& span) {
    auto type = std::make_unique<TypeNode>();
    type->kind = kind;
    type->span = span;
    type->text = std::move(text);
    return type;
}

[[nodiscard]] JsxAttribute* attribute_of(JsxNode& node, std::string_view name) {
    const auto found = std::ranges::find(node.attributes, name, &JsxAttribute::name);
    return found != node.attributes.end() ? &*found : nullptr;
}

// The arrow `onSubmit` names: written inline, or a `const`/function of the component.
[[nodiscard]] Expr* handler_of(ModuleItem& owner, JsxNode& form) {
    JsxAttribute* attribute = attribute_of(form, "onSubmit");
    if (attribute == nullptr || !attribute->expr) {
        return nullptr;
    }
    if (attribute->expr->kind == ExprKind::Arrow) {
        return attribute->expr.get();
    }
    if (attribute->expr->kind != ExprKind::Identifier) {
        return nullptr;
    }
    for (Statement& statement : owner.body) {
        if (statement.names.size() == 1 && statement.names.front() == attribute->expr->text &&
            statement.init && statement.init->kind == ExprKind::Arrow) {
            return statement.init.get();
        }
    }
    return nullptr;
}

// Replaces `data.<array>` with the state read and reports every other use of `data`.
struct DataUses {
    const std::string& data;
    const std::vector<const FieldArrayData*>& arrays;
    DiagnosticSink& sink;
    std::set<std::string> read;

    bool operator()(JsxNode&) {
        return true;
    }

    bool operator()(Expr& expr) {
        if (expr.kind == ExprKind::Member && expr.operands.size() == 1 && expr.operands[0] &&
            expr.operands[0]->kind == ExprKind::Identifier && expr.operands[0]->text == data) {
            const bool known = std::ranges::any_of(
                arrays, [&](const FieldArrayData* array) { return array->name == expr.text; });
            if (!known) {
                sink.error(kCode, "a submit handler reads only the field arrays of `" + data + "`",
                           expr.span, "read other fields through their own state");
                return false;
            }
            read.insert(expr.text);
            std::string state = "tsrData_" + expr.text;
            expr.kind = ExprKind::Identifier;
            expr.text = std::move(state);
            expr.operands.clear();
            expr.height = 1;
            return false;
        }
        if (expr.kind == ExprKind::Identifier && expr.text == data) {
            sink.error(kCode, "`" + data + "` is read only as `" + data + ".<field array>`",
                       expr.span, "read the array by name");
            return false;
        }
        return true;
    }
};

[[nodiscard]] std::string record_name(const std::string& owner, const std::string& array) {
    std::string out = "Tsr" + owner;
    bool upper = true;
    for (const char c : array) {
        const bool lower = c >= 'a' && c <= 'z';
        if (c != '_') {
            out += upper && lower ? static_cast<char>(c - 'a' + 'A') : c;
        }
        upper = c == '_';
    }
    return out + "Data";
}

// `const [tsrData_x, setTsrData_x] = useState<Element[]>([]);`
[[nodiscard]] Statement data_state(const std::string& name, std::string element, const Span& span) {
    auto list = make_type(TypeKind::Array, {}, span);
    list->height = 2;
    list->children.push_back(make_type(TypeKind::Name, std::move(element), span));
    ExprPtr call = make_call("useState", span);
    call->type_args.push_back(std::move(list));
    call->operands.push_back(make_operator(ExprKind::Array, {}, {}, span));
    Statement statement;
    statement.kind = StatementKind::Const;
    statement.span = span;
    statement.array_pattern = true;
    statement.names = {"tsrData_" + name, "setTsrData_" + name};
    statement.init = std::move(call);
    return statement;
}

// The record of one row, its members in column order: generated code builds it positionally.
[[nodiscard]] ModuleItem record_item(const std::string& name,
                                     const std::vector<std::string>& columns, const Span& span) {
    ModuleItem item;
    item.kind = ItemKind::TypeAlias;
    item.span = span;
    item.name = name;
    item.name_span = span;
    item.type = make_type(TypeKind::Object, {}, span);
    item.type->height = 2;
    for (const std::string& column : columns) {
        item.type->members.push_back(
            TypeMember{column, false, span, make_type(TypeKind::Name, "string", span)});
    }
    return item;
}

} // namespace

void rewrite_submit_data(ModuleItem& owner, const std::vector<FieldArrayData>& arrays,
                         std::vector<ModuleItem>& types, std::vector<Statement>& states,
                         DiagnosticSink& sink) {
    std::set<JsxNode*> done;
    std::set<Expr*> rewritten;
    for (const FieldArrayData& first : arrays) {
        if (first.form == nullptr || !done.insert(first.form).second) {
            continue;
        }
        Expr* handler = handler_of(owner, *first.form);
        if (handler == nullptr || handler->params.empty() || !rewritten.insert(handler).second) {
            continue;
        }
        if (handler->params.size() != 1 || !handler->param_pattern.empty() ||
            !handler->array_pattern.empty()) {
            sink.error(kCode, "a submit handler takes one parameter, `(data) => ...`",
                       handler->span, "name the parameter and read `data.<field array>`");
            continue;
        }
        std::vector<const FieldArrayData*> own;
        for (const FieldArrayData& array : arrays) {
            if (array.form == first.form) {
                own.push_back(&array);
            }
        }
        const std::string data = handler->params.front();
        DataUses uses{data, own, sink, {}};
        for (ExprPtr& statement : handler->operands) {
            if (statement) {
                walk_expr(*statement, uses);
            }
        }
        if (handler->is_async && !uses.read.empty()) {
            sink.error(kCode, "an async submit handler cannot read `" + data + "`", handler->span,
                       "make the handler synchronous and pass the values on");
        }
        handler->params.clear();
        handler->param_types.clear();
        handler->param_bindings.clear();
        for (const FieldArrayData* array : own) {
            if (!uses.read.contains(array->name)) {
                continue;
            }
            std::string element = "string";
            if (array->columns.size() != 1 || array->columns.front() != kFieldArrayValueColumn) {
                element = record_name(owner.name, array->name);
                types.push_back(record_item(element, array->columns, handler->span));
            }
            states.push_back(data_state(array->name, std::move(element), handler->span));
            JsxAttribute attribute;
            attribute.name = "data";
            attribute.name_span = array->array->span;
            attribute.kind = JsxAttrKind::String;
            attribute.string_value = "tsrData_" + array->name;
            attribute.span = array->array->span;
            array->array->attributes.push_back(std::move(attribute));
        }
    }
}

} // namespace tessera::compiler::jsx::shim
