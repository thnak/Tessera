// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_field_array_rows.hpp"
#include "shim_walk.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr const char* kCode = "TESSERA_FORMS_UNSUPPORTED";
constexpr std::string_view kCalls = "tsrFieldArray";

[[nodiscard]] JsxAttribute expression_attribute(std::string name, ExprPtr value, const Span& span) {
    JsxAttribute attribute;
    attribute.name = std::move(name);
    attribute.name_span = span;
    attribute.kind = JsxAttrKind::Expression;
    attribute.expr = std::move(value);
    attribute.span = span;
    return attribute;
}

[[nodiscard]] JsxAttribute string_attribute(std::string name, std::string value, const Span& span) {
    JsxAttribute attribute;
    attribute.name = std::move(name);
    attribute.name_span = span;
    attribute.kind = JsxAttrKind::String;
    attribute.string_value = std::move(value);
    attribute.span = span;
    return attribute;
}

[[nodiscard]] JsxPtr make_element(std::string tag, const Span& span) {
    auto node = std::make_unique<JsxNode>();
    node->kind = JsxKind::Element;
    node->tag = std::move(tag);
    node->span = span;
    node->tag_span = span;
    return node;
}

[[nodiscard]] JsxAttribute* find_attribute(JsxNode& node, std::string_view name) {
    for (JsxAttribute& attribute : node.attributes) {
        if (attribute.name == name) {
            return &attribute;
        }
    }
    return nullptr;
}

[[nodiscard]] bool is_identifier_name(std::string_view text) {
    return !text.empty() && !(text.front() >= '0' && text.front() <= '9') &&
           std::ranges::all_of(text, [](char c) {
               return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9');
           });
}

[[nodiscard]] bool is_handle(const Expr& expr, const FieldArrayUse& array) {
    return expr.kind == ExprKind::Identifier && expr.text == array.handle;
}

// `x.append(v)` / `x.remove(i)` / `x.insert(i, v)` as `tsrFieldArray.<method>("name", ...)`, the
// value spread into one argument per column.
class CallRewriter {
public:
    CallRewriter(const FieldArrayUse& array, DiagnosticSink& sink)
        : array_(array),
          sink_(sink) {}

    // True when `expr` was a method call of the handle (rewritten or reported).
    bool rewrite(Expr& expr) {
        if (expr.kind != ExprKind::Call || expr.operands.empty() || !expr.operands[0]) {
            return false;
        }
        Expr& callee = *expr.operands[0];
        if (callee.kind != ExprKind::Member || callee.operands.size() != 1 || !callee.operands[0] ||
            !is_handle(*callee.operands[0], array_)) {
            return false;
        }
        if (callee.text == "map") {
            return false;
        }
        const std::size_t given = expr.operands.size() - 1;
        const bool at = callee.text == "insert" || callee.text == "remove";
        const bool values = callee.text == "insert" || callee.text == "append";
        if (!at && !values) {
            fail("`" + callee.text + "` of a field array is not built yet", expr.span,
                 "use `append`, `remove` or `insert`");
            return true;
        }
        if (given < (at ? 1U : 0U) || given > (at ? 1U : 0U) + (values ? 1U : 0U)) {
            fail("`" + callee.text + "` has the wrong number of arguments", expr.span,
                 "write `append(value)`, `insert(index, value)` or `remove(index)`");
            return true;
        }
        std::vector<ExprPtr> args;
        args.push_back(make_string(array_.name, expr.span));
        std::size_t next = 1;
        if (at) {
            args.push_back(std::move(expr.operands[next++]));
        }
        if (values && next < expr.operands.size() &&
            !append_values(std::move(expr.operands[next]), args)) {
            return true;
        }
        const Span span = expr.span;
        ExprPtr call = make_method_call(std::string(kCalls), callee.text, std::move(args), span);
        expr = std::move(*call);
        return true;
    }

private:
    bool append_values(ExprPtr value, std::vector<ExprPtr>& args) {
        if (array_.columns.size() == 1 && array_.columns.front() == kFieldArrayValueColumn) {
            args.push_back(std::move(value));
            return true;
        }
        const Span span = value->span;
        const bool object = value->kind == ExprKind::Object && !value->spread_base &&
                            value->computed_keys.empty() &&
                            value->properties.size() == array_.columns.size();
        for (const std::string& column : array_.columns) {
            auto found = object ? std::ranges::find(value->properties, column, &ObjectProperty::key)
                                : value->properties.end();
            if (!object || found == value->properties.end() || !found->value) {
                fail("a row of `" + array_.name + "` is an object literal with every column", span,
                     "write one `column: value` per `Field` of the row");
                return false;
            }
            args.push_back(std::move(found->value));
        }
        return true;
    }

    void fail(std::string message, const Span& span, std::string suggestion) {
        sink_.error(kCode, std::move(message), span, std::move(suggestion));
    }

    const FieldArrayUse& array_;
    DiagnosticSink& sink_;
};

// The uses of the handle outside the row body: `.map` (the row list), `.length` and the methods.
class OwnerRewriter {
public:
    OwnerRewriter(FieldArrayUse& array, DiagnosticSink& sink)
        : array_(array),
          sink_(sink),
          calls_(array, sink) {}

    bool operator()(JsxNode&) {
        return true;
    }

    bool operator()(Expr& expr) {
        if (expr.kind == ExprKind::Member && expr.text == "length" && expr.operands.size() == 1 &&
            expr.operands[0] && is_handle(*expr.operands[0], array_)) {
            expr.operands[0]->text = array_.rows_state;
            return false;
        }
        if (calls_.rewrite(expr)) {
            walk_operands(expr);
            return false;
        }
        if (expr.kind == ExprKind::Call && expr.operands.size() == 2 && expr.operands[0] &&
            expr.operands[0]->kind == ExprKind::Member && expr.operands[0]->text == "map" &&
            expr.operands[0]->operands.size() == 1 && expr.operands[0]->operands[0] &&
            is_handle(*expr.operands[0]->operands[0], array_)) {
            replace_map(expr);
            return false;
        }
        if (is_handle(expr, array_)) {
            sink_.error(kCode, "a field array handle only has `map`, `length` and its methods",
                        expr.span, "read row values in the submit handler");
        }
        return true;
    }

private:
    void walk_operands(Expr& expr) {
        for (std::size_t i = 1; i < expr.operands.size(); ++i) {
            walk_expr(*expr.operands[i], *this);
        }
    }

    // `tsrRows_x.map((tsrKey, index) => <Row key={tsrKey} rowKey={tsrKey} index={index} />)`
    void replace_map(Expr& call) {
        const Span span = call.span;
        call.operands[0]->operands[0]->text = array_.rows_state;
        JsxPtr row = make_element(array_.row_component, span);
        row->self_closing = true;
        row->attributes.push_back(
            expression_attribute("key", make_identifier("tsrKey", span), span));
        row->attributes.push_back(
            expression_attribute("rowKey", make_identifier("tsrKey", span), span));
        row->attributes.push_back(
            expression_attribute(array_.index, make_identifier(array_.index, span), span));
        if (array_.uses_length) {
            row->attributes.push_back(expression_attribute(
                "tsrLength", make_member(make_identifier(array_.rows_state, span), "length", span),
                span));
        }
        auto element = std::make_unique<Expr>();
        element->kind = ExprKind::Jsx;
        element->span = span;
        element->height = 2;
        element->jsx = std::move(row);
        auto arrow = std::make_unique<Expr>();
        arrow->kind = ExprKind::Arrow;
        arrow->span = span;
        arrow->height = 3;
        arrow->params = {"tsrKey", array_.index};
        arrow->param_types.resize(2);
        arrow->operands.push_back(std::move(element));
        call.operands[1] = std::move(arrow);
    }

    FieldArrayUse& array_;
    DiagnosticSink& sink_;
    CallRewriter calls_;
};

// The row element: `Field` names become column names, the handle's uses become the row's props or
// the reserved calls, and anything read from the owning component is refused.
class RowRewriter {
public:
    RowRewriter(FieldArrayUse& array, const std::set<std::string>& outer, DiagnosticSink& sink)
        : array_(array),
          outer_(outer),
          sink_(sink),
          calls_(array, sink) {}

    bool operator()(JsxNode& node) {
        if (node.kind != JsxKind::Element) {
            return true;
        }
        if (node.tag == "FieldArray") {
            sink_.error(kCode, "a field array inside a field array is not supported", node.span,
                        "flatten the rows into one array");
            return false;
        }
        if (node.tag == "Field") {
            column_of(node);
        }
        return true;
    }

    bool operator()(Expr& expr) {
        if (expr.kind == ExprKind::Member && expr.text == "length" && expr.operands.size() == 1 &&
            expr.operands[0] && is_handle(*expr.operands[0], array_)) {
            const Span span = expr.span;
            ExprPtr prop = make_identifier("tsrLength", span);
            expr = std::move(*prop);
            array_.uses_length = true;
            return false;
        }
        if (expr.kind == ExprKind::Identifier) {
            if (expr.text == array_.handle) {
                sink_.error(kCode, "a row reads only `length` and the methods of its array",
                            expr.span, "read row values in the submit handler");
            } else if (expr.text == array_.item) {
                sink_.error(kCode, "a row reads its item only as the list key", expr.span,
                            "the row's `Field` shows and edits the value");
            } else if (outer_.contains(expr.text)) {
                sink_.error(kCode, "a row cannot read `" + expr.text + "` from the component yet",
                            expr.span, "move the read outside the `map`");
            }
            return false;
        }
        if (calls_.rewrite(expr)) {
            for (std::size_t i = 1; i < expr.operands.size(); ++i) {
                walk_expr(*expr.operands[i], *this);
            }
            return false;
        }
        return true;
    }

    // Columns first: a method call needs them to order a record's values.
    void collect_columns(JsxNode& node) {
        if (node.kind == JsxKind::Element && node.tag == "Field") {
            if (JsxAttribute* name = find_attribute(node, "name")) {
                if (const std::optional<std::string> column = column_name(*name)) {
                    if (std::ranges::find(array_.columns, *column) == array_.columns.end()) {
                        array_.columns.push_back(*column);
                    }
                }
            }
        }
        for (JsxPtr& child : node.children) {
            if (child) {
                collect_columns(*child);
            }
        }
        if (node.expr && node.expr->kind == ExprKind::Binary && node.expr->operands.size() == 2 &&
            node.expr->operands[1] && node.expr->operands[1]->jsx) {
            collect_columns(*node.expr->operands[1]->jsx);
        }
    }

private:
    // ``x.${index}`` is the unnamed column, ``x.${index}.sku`` the column `sku`.
    std::optional<std::string> column_name(const JsxAttribute& name) const {
        const Expr* expr = name.expr.get();
        if (name.kind != JsxAttrKind::Expression || expr == nullptr ||
            expr->kind != ExprKind::Template || expr->operands.size() != 1 ||
            expr->template_strings.size() != 2 || !expr->operands[0] ||
            expr->operands[0]->kind != ExprKind::Identifier ||
            expr->operands[0]->text != array_.index ||
            expr->template_strings[0] != array_.name + ".") {
            return std::nullopt;
        }
        const std::string& tail = expr->template_strings[1];
        if (tail.empty()) {
            return std::string(kFieldArrayValueColumn);
        }
        if (tail.front() != '.' || !is_identifier_name(std::string_view(tail).substr(1))) {
            return std::nullopt;
        }
        return tail.substr(1);
    }

    void column_of(JsxNode& node) {
        JsxAttribute* name = find_attribute(node, "name");
        const std::optional<std::string> column =
            name != nullptr ? column_name(*name) : std::nullopt;
        if (!column) {
            sink_.error(kCode,
                        "a `Field` in a row is named `" + array_.name + ".${" + array_.index +
                            "}` or `" + array_.name + ".${" + array_.index + "}.column`",
                        node.span, "name the field after its array and row index");
            return;
        }
        *name = string_attribute("name", *column, name->span);
    }

    FieldArrayUse& array_;
    const std::set<std::string>& outer_;
    DiagnosticSink& sink_;
    CallRewriter calls_;
};

// Finds the `.map` call of the handle in the render body.
class MapFinder {
public:
    explicit MapFinder(const std::string& handle)
        : handle_(handle) {}

    bool operator()(JsxNode&) {
        return true;
    }

    bool operator()(Expr& expr) {
        if (expr.kind == ExprKind::Call && expr.operands.size() == 2 && expr.operands[0] &&
            expr.operands[0]->kind == ExprKind::Member && expr.operands[0]->text == "map" &&
            expr.operands[0]->operands.size() == 1 && expr.operands[0]->operands[0] &&
            expr.operands[0]->operands[0]->kind == ExprKind::Identifier &&
            expr.operands[0]->operands[0]->text == handle_) {
            found.push_back(&expr);
            return false;
        }
        return true;
    }

    std::vector<Expr*> found;

private:
    const std::string& handle_;
};

} // namespace

// The element an arrow returns: an expression body, or a block that is one `return`.
JsxPtr* returned_element(Expr& arrow) {
    if (arrow.kind != ExprKind::Arrow || arrow.operands.size() != 1 || !arrow.operands[0]) {
        return nullptr;
    }
    Expr* body = arrow.operands[0].get();
    if (body->kind == ExprKind::Return && body->operands.size() == 1 && body->operands[0]) {
        body = body->operands[0].get();
    }
    if (body->kind != ExprKind::Jsx || !body->jsx || body->jsx->kind != JsxKind::Element) {
        return nullptr;
    }
    return &body->jsx;
}

std::vector<Expr*> find_row_maps(JsxNode& body, const std::string& handle) {
    MapFinder finder(handle);
    walk_jsx(body, finder);
    return std::move(finder.found);
}

void rewrite_row(JsxNode& element, FieldArrayUse& use, const std::set<std::string>& outer,
                 DiagnosticSink& sink) {
    RowRewriter rewriter(use, outer, sink);
    rewriter.collect_columns(element);
    walk_jsx(element, rewriter);
}

void rewrite_owner(JsxNode& body, FieldArrayUse& use, DiagnosticSink& sink) {
    OwnerRewriter rewriter(use, sink);
    walk_jsx(body, rewriter);
}

} // namespace tessera::compiler::jsx::shim
