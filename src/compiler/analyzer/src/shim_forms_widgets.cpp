// SPDX-License-Identifier: MIT

// The non-text controls of a registered field (docs/specs/forms-bridge-v1.md section 10.4). The
// generated form binding wires text edits only, so a checkbox or a `<select>` is a controlled
// widget over the field's mirror state, and the Field's `formValue` carries the mirror into the
// form controller. As for any HTML control, the file imports the library component
// (`Checkbox`, `HtmlSelect`); the lowering names the import when it is missing.

#include "shim_forms_build.hpp"
#include "shim_walk.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim::forms {
namespace {

constexpr std::string_view kCode = "TESSERA_FORMS_UNSUPPORTED";

// The field name of a `{...register("x")}` spread of `node`, or of a `<Controller name="x">`
// whose render is a checkbox; empty otherwise.
struct Checkboxes {
    FormContext& ctx;
    bool operator()(Expr&) const {
        return true;
    }
    bool operator()(JsxNode& node) const {
        if (node.kind != JsxKind::Element) {
            return true;
        }
        if (!ctx.locals.controller.empty() && node.tag == ctx.locals.controller) {
            const JsxAttribute* name = find_attribute(node, "name");
            const JsxAttribute* render = find_attribute(node, "render");
            if (name != nullptr && name->kind == JsxAttrKind::String && render != nullptr &&
                render->expr && holds_checkbox(*render->expr)) {
                ctx.checkboxes.insert(name->string_value);
            }
            return false;
        }
        if (widget_kind(node) != WidgetKind::Checkbox) {
            return true;
        }
        for (const JsxAttribute& attribute : node.attributes) {
            if (attribute.kind == JsxAttrKind::Spread && attribute.expr &&
                is_call_of(*attribute.expr, ctx.register_name) &&
                attribute.expr->operands.size() > 1) {
                ctx.checkboxes.insert(source_text(*attribute.expr->operands[1]));
            }
        }
        return true;
    }

    static bool holds_checkbox(const Expr& expr) {
        if (expr.jsx && widget_kind(*expr.jsx) == WidgetKind::Checkbox) {
            return true;
        }
        for (const ExprPtr& operand : expr.operands) {
            if (operand && holds_checkbox(*operand)) {
                return true;
            }
        }
        return false;
    }
};

ExprPtr is_true(const std::string& state, const Span& span) {
    std::vector<ExprPtr> sides;
    sides.push_back(make_identifier(state, span));
    sides.push_back(make_string("true", span));
    return make_operator(ExprKind::Binary, "===", std::move(sides), span);
}

ExprPtr change_arrow(ExprPtr body, const Span& span) {
    auto arrow = std::make_unique<Expr>();
    arrow->kind = ExprKind::Arrow;
    arrow->span = span;
    arrow->height = body->height + 1;
    arrow->operands.push_back(std::move(body));
    return arrow;
}

} // namespace

// The rules a `register(name, options)` / Controller `rules` object carries.
void read_rule_options(const Expr& options, FieldSpec& spec, const std::string& name,
                       DiagnosticSink& sink) {
    const auto message_of = [&](const Expr& value) {
        if (value.kind == ExprKind::Object) {
            const Expr* text = property(value, "message");
            return text != nullptr ? source_text(*text) : std::string();
        }
        return std::string();
    };
    const auto add = [&](std::string rule, const std::string& message) {
        spec.validators.push_back(std::move(rule));
        if (!message.empty()) {
            spec.validators.push_back("message:" + message);
        }
    };
    for (const ObjectProperty& member : options.properties) {
        if (!member.value) {
            continue;
        }
        const Expr& value = *member.value;
        const Expr* inner = value.kind == ExprKind::Object ? property(value, "value") : &value;
        const auto number = inner != nullptr ? literal_text(*inner) : std::nullopt;
        if (member.key == "required") {
            if (value.kind == ExprKind::Boolean && !value.boolean) {
                continue;
            }
            spec.has_required = true;
            add("required", value.kind == ExprKind::String ? value.text : message_of(value));
        } else if (member.key == "valueAsNumber") {
            spec.numeric = value.kind == ExprKind::Boolean && value.boolean;
        } else if ((member.key == "minLength" || member.key == "maxLength") && number) {
            add(member.key + ":" + *number, message_of(value));
        } else if ((member.key == "min" || member.key == "max") && number) {
            spec.numeric = true;
            spec.decimal = spec.decimal || number->find('.') != std::string::npos;
            const bool low = member.key == "min";
            add((spec.decimal ? std::string(low ? "decMin:" : "decMax:")
                              : std::string(low ? "numMin:" : "numMax:")) +
                    *number,
                message_of(value));
        } else {
            sink.report(kCode, Severity::Warning,
                        "`" + member.key + "` of field `" + name +
                            "` has no rule matrix form; it is dropped",
                        member.value->span, "it is checked on the server only");
        }
    }
}

WidgetKind widget_kind(const JsxNode& node) {
    if (node.tag == "textarea" || node.tag == "TextArea" || node.tag == "TextInput") {
        return WidgetKind::Text;
    }
    if (node.tag == "select") {
        return WidgetKind::Select;
    }
    if (node.tag != "input") {
        return WidgetKind::Other;
    }
    for (const JsxAttribute& attribute : node.attributes) {
        if (attribute.name == "type" && attribute.kind == JsxAttrKind::String) {
            if (attribute.string_value == "checkbox") {
                return WidgetKind::Checkbox;
            }
            if (attribute.string_value == "radio" || attribute.string_value == "file" ||
                attribute.string_value == "range" || attribute.string_value == "date" ||
                attribute.string_value == "time") {
                return WidgetKind::Other;
            }
        }
    }
    return WidgetKind::Text;
}

void scan_checkboxes(ModuleItem& item, FormContext& context) {
    Checkboxes visitor{context};
    walk_item(item, visitor);
}

std::string bind_widget(JsxNode& widget, const std::string& field, WidgetKind kind,
                        FormContext& context) {
    const Span span = widget.span;
    for (const JsxAttribute& attribute : widget.attributes) {
        const std::string& name = attribute.name;
        if (name == "onChange" || name == "value" || name == "defaultValue" || name == "checked" ||
            name == "defaultChecked") {
            context.sink->error(
                kCode,
                "`" + name + "` on the registered field `" + field + "`: the form owns its value",
                attribute.span, "seed it with `defaultValues`; read it with watch()");
            context.failed = true;
            return {};
        }
    }
    context.pushed.insert(field);
    const std::string state = add_mirror(context, field);
    const std::string setter = mirror_setter(state);
    auto set = make_call(setter, span);
    if (kind == WidgetKind::Checkbox) {
        std::vector<ExprPtr> parts;
        parts.push_back(is_true(state, span));
        parts.push_back(make_string("false", span));
        parts.push_back(make_string("true", span));
        ExprPtr next = make_operator(ExprKind::Conditional, {}, std::move(parts), span);
        set->height = next->height + 1;
        set->operands.push_back(std::move(next));
        widget.attributes.push_back(expression_attribute("checked", is_true(state, span), span));
        widget.attributes.push_back(
            expression_attribute("onChange", change_arrow(std::move(set), span), span));
        return " checked={" + state + " === \"true\"} onChange={() => " + setter + "(" + state +
               " === \"true\" ? \"false\" : \"true\")}";
    }
    set->operands.push_back(make_identifier("tsrValue", span));
    ExprPtr arrow = change_arrow(std::move(set), span);
    arrow->params.emplace_back("tsrValue");
    arrow->param_types.emplace_back();
    widget.attributes.push_back(expression_attribute("value", make_identifier(state, span), span));
    widget.attributes.push_back(expression_attribute("onChange", std::move(arrow), span));
    // Written as HTML reads it: the front end turns `e.target.value` into the value again.
    return " value={" + state + "} onChange={(e) => " + setter + "(e.target.value)}";
}

} // namespace tessera::compiler::jsx::shim::forms
