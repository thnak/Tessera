// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_field_array.hpp"
#include "shim_field_array_data.hpp"
#include "shim_field_array_rows.hpp"
#include "shim_walk.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr const char* kCode = "TESSERA_FORMS_UNSUPPORTED";

[[nodiscard]] ExprPtr make_number(std::size_t value, const Span& span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Number;
    expr->span = span;
    expr->text = std::to_string(value);
    expr->number = static_cast<double>(value);
    return expr;
}

[[nodiscard]] ExprPtr make_array(std::vector<ExprPtr> elements, const Span& span) {
    return make_operator(ExprKind::Array, {}, std::move(elements), span);
}

[[nodiscard]] ExprPtr string_array(const std::vector<std::string>& values, const Span& span) {
    std::vector<ExprPtr> elements;
    elements.reserve(values.size());
    for (const std::string& value : values) {
        elements.push_back(make_string(value, span));
    }
    return make_array(std::move(elements), span);
}

[[nodiscard]] TypePtr name_type(std::string name, const Span& span) {
    auto type = std::make_unique<TypeNode>();
    type->kind = TypeKind::Name;
    type->span = span;
    type->text = std::move(name);
    return type;
}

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

[[nodiscard]] std::string pascal(std::string_view text) {
    std::string out;
    bool upper = true;
    for (const char c : text) {
        const bool lower = c >= 'a' && c <= 'z';
        const bool word = lower || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (word) {
            out += upper && lower ? static_cast<char>(c - 'a' + 'A') : c;
        }
        upper = !word;
    }
    return out;
}

[[nodiscard]] bool is_identifier_name(std::string_view text) {
    return !text.empty() && !(text.front() >= '0' && text.front() <= '9') &&
           std::ranges::all_of(text, [](char c) {
               return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9');
           });
}

class Rewriter {
public:
    Rewriter(Module& module, DiagnosticSink& sink)
        : module_(module),
          sink_(sink) {}

    void run(std::size_t item_index) {
        ModuleItem& owner = module_.items[item_index];
        outer_.clear();
        for (const PropBinding& prop : owner.props_bindings) {
            outer_.insert(prop.name);
        }
        if (!owner.props_name.empty()) {
            outer_.insert(owner.props_name);
        }
        for (const Statement& statement : owner.body) {
            outer_.insert(statement.names.begin(), statement.names.end());
        }
        names_.clear();
        if (owner.returned) {
            visit(*owner.returned, nullptr, owner);
        }
        std::vector<Statement> data;
        rewrite_submit_data(owner, submitted_, rows, data, sink_);
        submitted_.clear();
        for (Statement& statement : data) {
            states.emplace_back(0, std::move(statement));
        }
    }

    std::vector<ModuleItem> rows;
    std::vector<std::pair<std::size_t, Statement>> states;
    bool any = false;

private:
    void visit(JsxNode& node, JsxNode* form, ModuleItem& owner) {
        if (node.kind == JsxKind::Element) {
            if (node.tag == "Form" || node.tag == "form") {
                form = &node;
            }
            if (node.tag == "FieldArray") {
                rewrite(node, form, owner);
                return;
            }
        }
        for (JsxPtr& child : node.children) {
            if (child) {
                visit(*child, form, owner);
            }
        }
        if (node.expr) {
            visit_expr(*node.expr, form, owner);
        }
    }

    void visit_expr(Expr& expr, JsxNode* form, ModuleItem& owner) {
        if (expr.jsx) {
            visit(*expr.jsx, form, owner);
        }
        for (ExprPtr& operand : expr.operands) {
            if (operand) {
                visit_expr(*operand, form, owner);
            }
        }
    }

    void fail(const std::string& message, const Span& span, std::string suggestion) {
        sink_.error(kCode, message, span, std::move(suggestion));
    }

    void rewrite(JsxNode& node, JsxNode* form, ModuleItem& owner) {
        any = true;
        FieldArrayUse array;
        JsxAttribute* name = find_attribute(node, "name");
        if (name == nullptr || name->kind != JsxAttrKind::String ||
            !is_identifier_name(name->string_value)) {
            fail("`FieldArray` needs a literal `name` that is an identifier", node.span,
                 "write `<FieldArray name=\"items\">`");
            return;
        }
        array.name = name->string_value;
        if (!names_.insert(array.name).second) {
            fail("two field arrays are named `" + array.name + "`", node.span,
                 "rename one of them");
            return;
        }
        ExprPtr* render = nullptr;
        std::size_t containers = 0;
        for (JsxPtr& child : node.children) {
            if (child && child->kind == JsxKind::ExprContainer && child->expr) {
                render = &child->expr;
                ++containers;
            } else if (child && child->kind != JsxKind::ExprContainer) {
                containers += 2;
            }
        }
        if (containers != 1 || (*render)->kind != ExprKind::Arrow ||
            (*render)->params.size() != 1) {
            fail("`FieldArray` takes one render function `{(" + array.name + ") => ...}`",
                 node.span, "wrap the content in that function");
            return;
        }
        array.handle = (*render)->params.front();
        array.rows_state = "tsrRows_" + array.name;
        array.row_component = owner.name + pascal(array.name) + "Row";
        JsxPtr* body = returned_element(**render);
        if (body == nullptr) {
            fail("the render function of `FieldArray` returns one element", node.span,
                 "wrap the rows in a `View`");
            return;
        }
        const std::vector<Expr*> maps = find_row_maps(**body, array.handle);
        if (maps.size() != 1) {
            fail("the render function of `FieldArray` maps its rows exactly once", node.span,
                 "write one `{" + array.handle + ".map((item, index) => ...)}`");
            return;
        }
        Expr& rows_arrow = *maps.front()->operands[1];
        JsxPtr* row = returned_element(rows_arrow);
        if (row == nullptr || rows_arrow.params.empty() || rows_arrow.params.size() > 2) {
            fail("a row body is one element", maps.front()->span,
                 "wrap the row's content in a `View`");
            return;
        }
        array.item = rows_arrow.params[0];
        array.index = rows_arrow.params.size() == 2 ? rows_arrow.params[1] : "tsrIndex";
        JsxPtr element = std::move(*row);
        std::erase_if(element->attributes,
                      [](const JsxAttribute& attribute) { return attribute.name == "key"; });

        std::set<std::string> outer = outer_;
        outer.erase(array.index);
        outer.erase(array.item);
        rewrite_row(*element, array, outer, sink_);
        if (array.columns.empty()) {
            fail("a row of `" + array.name + "` has no `Field`", node.span,
                 "add `<Field name={`" + array.name + ".${index}`}>`");
            return;
        }
        rewrite_owner(**body, array, sink_);

        std::vector<std::string> seed;
        const std::size_t count = take_seed(form, array, seed);
        add_row_component(owner, array, std::move(element));
        add_state(array, count, node.span);

        JsxPtr content = std::move(*body);
        node.children.clear();
        node.children.push_back(std::move(content));
        const Span span = node.span;
        node.attributes.push_back(
            expression_attribute("columns", string_array(array.columns, span), span));
        node.attributes.push_back(expression_attribute("seed", string_array(seed, span), span));
        node.attributes.push_back(
            expression_attribute("rows", make_identifier(array.rows_state, span), span));
        submitted_.push_back(FieldArrayData{form, &node, array.name, array.columns});
    }

    // Moves `initial.<name>` of the enclosing Form into `<row>.<column>=value` seeds.
    std::size_t take_seed(JsxNode* form, const FieldArrayUse& array,
                          std::vector<std::string>& seed) {
        JsxAttribute* initial = form != nullptr ? find_attribute(*form, "initial") : nullptr;
        if (initial == nullptr || !initial->expr || initial->expr->kind != ExprKind::Object) {
            return 0;
        }
        std::vector<ObjectProperty>& properties = initial->expr->properties;
        const auto found = std::ranges::find(properties, array.name, &ObjectProperty::key);
        if (found == properties.end()) {
            return 0;
        }
        const ExprPtr list = std::move(found->value);
        properties.erase(found);
        if (!list || list->kind != ExprKind::Array) {
            fail("`initial." + array.name + "` is a literal array", initial->span,
                 "write one entry per row");
            return 0;
        }
        const bool plain =
            array.columns.size() == 1 && array.columns.front() == kFieldArrayValueColumn;
        for (std::size_t row = 0; row < list->operands.size(); ++row) {
            const Expr* entry = list->operands[row].get();
            for (const std::string& column : array.columns) {
                const Expr* value = entry;
                if (!plain) {
                    value = nullptr;
                    if (entry != nullptr && entry->kind == ExprKind::Object) {
                        const auto cell =
                            std::ranges::find(entry->properties, column, &ObjectProperty::key);
                        value = cell != entry->properties.end() ? cell->value.get() : nullptr;
                    }
                }
                if (value == nullptr ||
                    (value->kind != ExprKind::String && value->kind != ExprKind::Number)) {
                    fail("a row of `initial." + array.name +
                             "` holds a string or number literal for every column",
                         initial->span, "write every column of every row");
                    return 0;
                }
                seed.push_back(std::to_string(row) + "." + column + "=" + value->text);
            }
        }
        return list->operands.size();
    }

    void add_row_component(const ModuleItem& owner, const FieldArrayUse& array, JsxPtr element) {
        const Span span = element->span;
        ModuleItem item;
        item.kind = ItemKind::Component;
        item.span = span;
        item.name = array.row_component;
        item.name_span = span;
        item.has_props = true;
        item.props_destructured = true;
        auto type = std::make_unique<TypeNode>();
        type->kind = TypeKind::Object;
        type->span = span;
        type->height = 2;
        std::vector<std::string> props = {"rowKey", array.index};
        if (array.uses_length) {
            props.emplace_back("tsrLength");
        }
        for (const std::string& prop : props) {
            item.props_bindings.push_back(PropBinding{prop, span, nullptr});
            type->members.push_back(TypeMember{prop, false, span, name_type("int", span)});
        }
        item.props_type = std::move(type);
        JsxPtr wrapper = make_element("FieldArrayRow", span);
        wrapper->attributes.push_back(string_attribute("name", array.name, span));
        wrapper->attributes.push_back(
            expression_attribute("rowKey", make_identifier("rowKey", span), span));
        wrapper->height = element->height + 1;
        wrapper->children.push_back(std::move(element));
        item.returned = std::move(wrapper);
        item.valid = owner.valid;
        rows.push_back(std::move(item));
    }

    // `const [tsrRows_x, setTsrRows_x] = useState<int[]>([1, ...]);`: the keys the controller
    // assigns to the seeded rows, so the first build already lists them.
    void add_state(const FieldArrayUse& array, std::size_t count, const Span& span) {
        std::vector<ExprPtr> keys;
        for (std::size_t i = 0; i < count; ++i) {
            keys.push_back(make_number(i + 1, span));
        }
        ExprPtr call = make_call("useState", span);
        auto list = std::make_unique<TypeNode>();
        list->kind = TypeKind::Array;
        list->span = span;
        list->height = 2;
        list->children.push_back(name_type("int", span));
        call->type_args.push_back(std::move(list));
        call->operands.push_back(make_array(std::move(keys), span));
        call->height = 4;
        Statement statement;
        statement.kind = StatementKind::Const;
        statement.span = span;
        statement.array_pattern = true;
        statement.names = {array.rows_state, "setTsrRows_" + array.name};
        statement.init = std::move(call);
        states.emplace_back(0, std::move(statement));
    }

    Module& module_;
    DiagnosticSink& sink_;
    std::set<std::string> outer_;
    std::set<std::string> names_;
    std::vector<FieldArrayData> submitted_;
};

[[nodiscard]] bool imports_name(const Module& module, std::string_view name,
                                std::string_view prefix) {
    return std::ranges::any_of(module.items, [&](const ModuleItem& item) {
        return item.kind == ItemKind::Import && item.source.starts_with(prefix) &&
               std::ranges::any_of(item.names,
                                   [&](const ImportName& entry) { return entry.local() == name; });
    });
}

void add_import(Module& module, std::string source, std::string name) {
    ModuleItem import;
    import.kind = ItemKind::Import;
    import.source = std::move(source);
    ImportName entry;
    entry.name = std::move(name);
    import.names.push_back(std::move(entry));
    module.items.insert(module.items.begin(), std::move(import));
}

} // namespace

void rewrite_field_arrays(Module& module, DiagnosticSink& sink) {
    if (!imports_name(module, "FieldArray", "tessera-ui")) {
        return; // a project's own `FieldArray` is an ordinary component
    }
    Rewriter rewriter(module, sink);
    for (std::size_t i = 0; i < module.items.size(); ++i) {
        if (module.items[i].kind != ItemKind::Component) {
            continue;
        }
        rewriter.run(i);
        for (auto& [unused, statement] : rewriter.states) {
            module.items[i].body.insert(module.items[i].body.begin(), std::move(statement));
        }
        rewriter.states.clear();
    }
    if (rewriter.rows.empty()) {
        return;
    }
    for (ModuleItem& row : rewriter.rows) {
        module.items.push_back(std::move(row));
    }
    add_import(module, "tessera-ui/FieldArrayRow", "FieldArrayRow");
    if (!imports_name(module, "useState", "tessera") &&
        !imports_name(module, "useState", "react")) {
        add_import(module, "tessera", "useState");
    }
}

} // namespace tessera::compiler::jsx::shim
