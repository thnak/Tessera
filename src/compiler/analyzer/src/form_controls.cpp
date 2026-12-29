// SPDX-License-Identifier: MIT

// See form_controls.hpp. Two rewrites, both on the AST of one component:
//
//   * `onChange`: `e.target.value` (and `e.currentTarget.value`) becomes the parameter itself, which
//     is the adapter's string; `onChange={setX}` becomes `(v) => setX(v)`. A handler declared in the
//     body and passed by name is rewritten the same way.
//   * `<select>`: the `<option>` children become the attributes `#values`, `#options` and
//     `#optionDisabled` (`#` cannot be written in JSX; the lowering strips it). A static option is
//     one array element; `list.map(..)` and `cond && <option/>` are spread into the same arrays.

#include "form_controls.hpp"

#include "hook_expansion_internal.hpp"
#include "shim_walk.hpp"

#include <algorithm>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

using internal::clone_expr;

constexpr std::string_view kTagCode = "TESSERA_JSX_SUBSET_HTML_TAG";
constexpr std::string_view kAttrCode = "TESSERA_JSX_SUBSET_HTML_ATTR";

// What one option contributes to each of the three lists.
struct OptionValues {
    ExprPtr value;
    ExprPtr label;
    ExprPtr disabled;
    bool can_disable = false;
};

ExprPtr make_expr(ExprKind kind, Span span, std::string text = {}) {
    auto expr = std::make_unique<Expr>();
    expr->kind = kind;
    expr->span = span;
    expr->text = std::move(text);
    return expr;
}

void adopt(Expr& parent, ExprPtr child) {
    parent.height = std::max(parent.height, child->height + 1);
    parent.operands.push_back(std::move(child));
}

// `${a}b${c}`: the string HTML would make of an option's mixed text or non-string value.
struct TextBuilder {
    std::vector<std::string> strings{std::string()};
    std::vector<ExprPtr> parts;

    void add(std::string_view text) {
        strings.back() += text;
    }
    void add(const Expr& expr) {
        if (expr.kind == ExprKind::String) {
            add(expr.text);
            return;
        }
        parts.push_back(clone_expr(expr));
        strings.emplace_back();
    }
    ExprPtr take(Span span) {
        if (parts.empty()) {
            return make_expr(ExprKind::String, span, std::move(strings.front()));
        }
        ExprPtr result = make_expr(ExprKind::Template, span);
        result->template_strings = std::move(strings);
        for (ExprPtr& part : parts) {
            adopt(*result, std::move(part));
        }
        return result;
    }
};

class Options {
public:
    explicit Options(DiagnosticSink& sink) : sink_(sink) {}

    // Appends the list elements of one child of the `<select>`; false after reporting.
    bool add_child(const JsxNode& child) {
        if (child.kind == JsxKind::Element) {
            OptionValues option;
            if (!read_option(child, option)) {
                return false;
            }
            push(std::move(option));
            return true;
        }
        if (child.kind == JsxKind::ExprContainer) {
            return !child.expr || add_expr(*child.expr);
        }
        if (child.kind == JsxKind::Text &&
            child.text.find_first_not_of(" \t\r\n") == std::string::npos) {
            return true;
        }
        return fail(child.span, "a `<select>` holds only `<option>` elements");
    }

    void attach(JsxNode& select) {
        append(select, "#values", values_);
        append(select, "#options", labels_);
        if (any_disabled_) {
            append(select, "#optionDisabled", disabled_);
        }
    }

private:
    bool fail(Span span, std::string message) {
        sink_.error(kTagCode, std::move(message), span,
                    "write `<option value=..>` children, or `list.map((x) => <option ..>)`; "
                    "groups and multiple selection are library components");
        return false;
    }

    static void append(JsxNode& select, std::string name, std::vector<ExprPtr>& elements) {
        if (elements.empty()) {
            return;
        }
        JsxAttribute attribute;
        attribute.name = std::move(name);
        attribute.name_span = select.tag_span;
        attribute.span = select.tag_span;
        attribute.kind = JsxAttrKind::Expression;
        // One `.map` alone is the list itself, not an array around its spread.
        if (elements.size() == 1 && elements.front()->kind == ExprKind::Spread) {
            attribute.expr = std::move(elements.front()->operands.front());
        } else {
            attribute.expr = make_expr(ExprKind::Array, select.tag_span);
            for (ExprPtr& element : elements) {
                adopt(*attribute.expr, std::move(element));
            }
        }
        select.attributes.push_back(std::move(attribute));
    }

    static ExprPtr spread(ExprPtr list) {
        ExprPtr result = make_expr(ExprKind::Spread, list->span);
        adopt(*result, std::move(list));
        return result;
    }

    // `[""].filter(() => when).map(() => element)`: the element, or no element. There is no
    // conditional between lists to write it with (an empty array literal has no element type).
    static ExprPtr one_of(ExprPtr element, const Expr& when) {
        const Span span = element->span;
        ExprPtr list = make_expr(ExprKind::Array, span);
        adopt(*list, make_expr(ExprKind::String, span));
        const auto over = [span](ExprPtr source, std::string method, ExprPtr body) {
            ExprPtr member = make_expr(ExprKind::Member, span, std::move(method));
            adopt(*member, std::move(source));
            ExprPtr arrow = make_expr(ExprKind::Arrow, span);
            arrow->params.emplace_back("tsrOnce");
            arrow->param_types.emplace_back();
            adopt(*arrow, std::move(body));
            ExprPtr call = make_expr(ExprKind::Call, span);
            adopt(*call, std::move(member));
            adopt(*call, std::move(arrow));
            return call;
        };
        list = over(std::move(list), "filter", clone_expr(when));
        return over(std::move(list), "map", std::move(element));
    }

    void push(OptionValues option, const Expr* when = nullptr) {
        any_disabled_ = any_disabled_ || option.can_disable;
        const auto element = [when](ExprPtr value) {
            return when == nullptr ? std::move(value) : spread(one_of(std::move(value), *when));
        };
        values_.push_back(element(std::move(option.value)));
        labels_.push_back(element(std::move(option.label)));
        disabled_.push_back(element(std::move(option.disabled)));
    }

    void push_list(OptionValues option) {
        any_disabled_ = any_disabled_ || option.can_disable;
        values_.push_back(spread(std::move(option.value)));
        labels_.push_back(spread(std::move(option.label)));
        disabled_.push_back(spread(std::move(option.disabled)));
    }

    bool add_expr(const Expr& expr) {
        if (expr.kind == ExprKind::Jsx && expr.jsx) {
            return add_child(*expr.jsx);
        }
        // `cond && <option/>`
        if (expr.kind == ExprKind::Binary && expr.text == "&&" && expr.operands.size() == 2 &&
            expr.operands[1]->kind == ExprKind::Jsx && expr.operands[1]->jsx) {
            OptionValues option;
            if (!read_option(*expr.operands[1]->jsx, option)) {
                return false;
            }
            push(std::move(option), expr.operands[0].get());
            return true;
        }
        return add_map(expr);
    }

    // `list.map((x) => <option key={..} value={..}>..</option>)`: the same map three times.
    bool add_map(const Expr& call) {
        const bool map = call.kind == ExprKind::Call && call.operands.size() == 2 &&
                         call.operands[0]->kind == ExprKind::Member &&
                         call.operands[0]->text == "map" &&
                         call.operands[1]->kind == ExprKind::Arrow &&
                         !call.operands[1]->arrow_block_body &&
                         call.operands[1]->operands.size() == 1 &&
                         call.operands[1]->operands[0]->kind == ExprKind::Jsx &&
                         call.operands[1]->operands[0]->jsx;
        if (!map) {
            return fail(call.span, "the options of a `<select>` are not in a form the compiler reads");
        }
        OptionValues option;
        if (!read_option(*call.operands[1]->operands[0]->jsx, option)) {
            return false;
        }
        const auto mapped = [&](ExprPtr body) {
            ExprPtr result = clone_expr(call);
            Expr& arrow = *result->operands[1];
            arrow.height = body->height + 1;
            arrow.operands[0] = std::move(body);
            return result;
        };
        option.value = mapped(std::move(option.value));
        option.label = mapped(std::move(option.label));
        option.disabled = mapped(std::move(option.disabled));
        push_list(std::move(option));
        return true;
    }

    bool read_option(const JsxNode& option, OptionValues& out) {
        if (option.kind != JsxKind::Element || option.tag != "option") {
            return fail(option.span, "a `<select>` holds only `<option>` elements" +
                                         (option.tag == "optgroup"
                                              ? std::string("; `<optgroup>` is not supported")
                                              : std::string()));
        }
        TextBuilder label;
        for (const JsxPtr& part : option.children) {
            if (part->kind == JsxKind::Text) {
                label.add(part->text);
            } else if (part->kind == JsxKind::ExprContainer) {
                if (part->expr) {
                    label.add(*part->expr);
                }
            } else {
                return fail(part->span, "an `<option>` holds text only");
            }
        }
        out.label = label.take(option.span);
        out.disabled = make_expr(ExprKind::Boolean, option.span);
        for (const JsxAttribute& attribute : option.attributes) {
            if (attribute.name == "key") {
                continue;
            }
            if (attribute.name == "value" && attribute.kind == JsxAttrKind::String) {
                out.value = make_expr(ExprKind::String, attribute.span, attribute.string_value);
            } else if (attribute.name == "value" && attribute.expr) {
                TextBuilder value;
                value.add(*attribute.expr);
                out.value = value.take(attribute.span);
            } else if (attribute.name == "disabled" && attribute.kind != JsxAttrKind::String) {
                if (attribute.kind == JsxAttrKind::Flag) {
                    out.disabled->boolean = true;
                } else if (attribute.expr) {
                    out.disabled = clone_expr(*attribute.expr);
                }
                out.can_disable = true;
            } else {
                sink_.error(kAttrCode,
                            "`" + attribute.name + "` is not supported on an `<option>`",
                            attribute.span,
                            "an `<option>` takes `value`, `disabled` and `key`; choose the initial "
                            "option with `defaultValue` on the `<select>`");
                return false;
            }
        }
        if (!out.value) {
            out.value = clone_expr(*out.label);
        }
        return true;
    }

    DiagnosticSink& sink_;
    std::vector<ExprPtr> values_;
    std::vector<ExprPtr> labels_;
    std::vector<ExprPtr> disabled_;
    bool any_disabled_ = false;
};

bool is_named(const Expr& expr, std::string_view name) {
    return expr.kind == ExprKind::Identifier && expr.text == name;
}

// Replaces `<param>.target.value` with `<param>`, and reports any other use of the event: the
// adapter passes the value, so there is no event object behind the parameter.
class EventReads {
public:
    EventReads(std::string_view param, DiagnosticSink& sink) : param_(param), sink_(sink) {}

    void rewrite(ExprPtr& expr) {
        if (!expr) {
            return;
        }
        if (is_value_read(*expr)) {
            ExprPtr base = std::move(expr->operands[0]->operands[0]);
            base->span = expr->span;
            expr = std::move(base);
            return;
        }
        if (is_named(*expr, param_)) {
            sink_.error(kAttrCode,
                        "the `onChange` of this element gives only `" + std::string(param_) +
                            ".target.value`",
                        expr->span,
                        "read `e.target.value`; there is no event object, and no `files`");
            return;
        }
        if (expr->kind == ExprKind::Arrow &&
            std::ranges::find(expr->params, param_) != expr->params.end()) {
            return;
        }
        for (ExprPtr& operand : expr->operands) {
            rewrite(operand);
        }
        for (ObjectProperty& property : expr->properties) {
            rewrite(property.value);
        }
        rewrite(expr->spread_base);
        for (ExprPtr& part : expr->spread_parts) {
            rewrite(part);
        }
    }

private:
    [[nodiscard]] bool is_value_read(const Expr& expr) const {
        if (expr.kind != ExprKind::Member || expr.text != "value" || expr.operands.empty()) {
            return false;
        }
        const Expr& target = *expr.operands[0];
        return target.kind == ExprKind::Member &&
               (target.text == "target" || target.text == "currentTarget") &&
               !target.operands.empty() && is_named(*target.operands[0], param_);
    }

    std::string_view param_;
    DiagnosticSink& sink_;
};

void rewrite_handler(Expr& arrow, DiagnosticSink& sink) {
    if (arrow.kind != ExprKind::Arrow || arrow.params.size() != 1) {
        return;
    }
    EventReads reads(arrow.params.front(), sink);
    for (ExprPtr& statement : arrow.operands) {
        reads.rewrite(statement);
    }
    // `(e: ChangeEvent) =>`: the parameter is the value now; the lowering types it.
    for (TypePtr& type : arrow.param_types) {
        type.reset();
    }
}

bool is_state_setter(const ModuleItem& component, std::string_view name) {
    return std::ranges::any_of(component.body, [&](const Statement& statement) {
        return statement.array_pattern && statement.names.size() == 2 && statement.names[1] == name;
    });
}

class Rewriter {
public:
    Rewriter(ModuleItem& component, DiagnosticSink& sink) : component_(component), sink_(sink) {}

    bool operator()(JsxNode& node) {
        if (node.kind != JsxKind::Element) {
            return true;
        }
        const bool select = node.tag == "select";
        if (!select && !(node.tag == "input" && is_value_input(node))) {
            return true;
        }
        for (JsxAttribute& attribute : node.attributes) {
            if (attribute.name == "onChange" && attribute.expr) {
                rewrite_change(attribute.expr);
            }
            if (!attribute.name.empty() && attribute.name.front() == '#') {
                return false; // already rewritten
            }
        }
        if (select) {
            rewrite_select(node);
        }
        return true;
    }

    bool operator()(Expr&) {
        return true;
    }

private:
    static bool is_value_input(const JsxNode& node) {
        return std::ranges::any_of(node.attributes, [](const JsxAttribute& attribute) {
            return attribute.name == "type" && attribute.kind == JsxAttrKind::String &&
                   (attribute.string_value == "date" || attribute.string_value == "time" ||
                    attribute.string_value == "file");
        });
    }

    void rewrite_change(ExprPtr& handler) {
        if (handler->kind == ExprKind::Arrow) {
            rewrite_handler(*handler, sink_);
            return;
        }
        if (handler->kind != ExprKind::Identifier) {
            return;
        }
        if (is_state_setter(component_, handler->text)) {
            const Span span = handler->span;
            const std::string param = "tsrValue";
            ExprPtr call = make_expr(ExprKind::Call, span);
            adopt(*call, std::move(handler));
            adopt(*call, make_expr(ExprKind::Identifier, span, param));
            handler = make_expr(ExprKind::Arrow, span);
            handler->params.push_back(param);
            handler->param_types.emplace_back();
            adopt(*handler, std::move(call));
            return;
        }
        for (Statement& statement : component_.body) {
            if (statement.names.size() == 1 && statement.names.front() == handler->text &&
                statement.init && statement.init->kind == ExprKind::Arrow &&
                statement.init->params.size() == 1 && rewritten_.insert(handler->text).second) {
                Expr& arrow = *statement.init;
                rewrite_handler(arrow, sink_);
                auto type = std::make_unique<TypeNode>();
                type->kind = TypeKind::Name;
                type->span = arrow.span;
                type->text = "string";
                arrow.param_types.resize(1);
                arrow.param_types.front() = std::move(type);
            }
        }
    }

    void rewrite_select(JsxNode& select) {
        Options options(sink_);
        for (const JsxPtr& child : select.children) {
            if (child && !options.add_child(*child)) {
                break;
            }
        }
        options.attach(select);
        select.children.clear();
    }

    ModuleItem& component_;
    DiagnosticSink& sink_;
    std::set<std::string> rewritten_;
};

} // namespace

void rewrite_form_controls(Module& module, DiagnosticSink& sink) {
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            Rewriter rewriter(item, sink);
            walk_item(item, rewriter);
        }
    }
}

} // namespace tessera::compiler::jsx::shim
