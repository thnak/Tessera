// SPDX-License-Identifier: MIT

// The JSX half of the react-hook-form shim (docs/specs/forms-and-validation-v1.md section 10.4):
//
//   <form onSubmit={handleSubmit(save)}>  ->  <Form initial={[...]} onSubmit={save} ...state props>
//   <input {...register("email")} />      ->  <Field name="email" validators={[...]}><input
//   /></Field> <Controller name render={({ field }) => <input {...field} />} />   ->  the same
//   Field {errors.email && <p>...</p>}          ->  removed: the Field renders its own error
//
// The result is ordinary subset JSX over the library `Form` and `Field`, so the existing form
// binding (section 5.2) does the rest and nothing new reaches the IR.

#include "shim_forms_build.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim::forms {
namespace {

constexpr std::string_view kCode = "TESSERA_FORMS_UNSUPPORTED";

class Rewriter {
public:
    Rewriter(ModuleItem& item, FormContext& context)
        : item_(item),
          ctx_(context) {}

    void run() {
        if (item_.returned) {
            rewrite_slot(item_.returned);
        }
    }

private:
    void fail(const std::string& message, const Span& span, const std::string& hint = {}) {
        ctx_.sink->error(kCode, message, span, hint);
        ctx_.failed = true;
    }

    void record(const Span& span, std::string text) {
        if (ctx_.edits != nullptr) {
            ctx_.edits->replace(span, std::move(text));
        }
    }

    [[nodiscard]] std::string_view source() const {
        return ctx_.edits != nullptr ? ctx_.edits->source : std::string_view();
    }

    void rewrite_expr(Expr& expr) {
        for (ExprPtr& operand : expr.operands) {
            if (operand) {
                rewrite_expr(*operand);
            }
        }
        for (ObjectProperty& member : expr.properties) {
            if (member.value) {
                rewrite_expr(*member.value);
            }
        }
        if (expr.jsx) {
            rewrite_slot(expr.jsx);
        }
    }

    void rewrite_children(JsxNode& node) {
        for (std::size_t index = 0; index < node.children.size();) {
            JsxNode& child = *node.children[index];
            if (child.kind == JsxKind::ExprContainer && child.expr &&
                mentions(*child.expr, ctx_.errors_name)) {
                if (is_error_block(*child.expr, ctx_.errors_name)) {
                    record(child.span, "");
                    node.children.erase(node.children.begin() + static_cast<std::ptrdiff_t>(index));
                    continue;
                }
                fail(
                    "`" + ctx_.errors_name + "` is read in a form this shim cannot lower",
                    child.span,
                    "the Field renders its own error; write `{errors.x && <p>...</p>}` or drop it");
            }
            rewrite_slot(node.children[index]);
            ++index;
        }
    }

    void rewrite_slot(JsxPtr& slot) {
        JsxNode& node = *slot;
        if (node.kind == JsxKind::Element) {
            if (node.tag == "form") {
                if (const JsxAttribute* submit = find_attribute(node, "onSubmit");
                    submit != nullptr && submit->expr &&
                    is_call_of(*submit->expr, ctx_.handle_name)) {
                    convert_form(slot);
                    return;
                }
            }
            if (!ctx_.locals.controller.empty() && node.tag == ctx_.locals.controller) {
                convert_controller(slot);
                return;
            }
            if ((node.tag == "input" || node.tag == "textarea") && registered(node) != nullptr) {
                convert_input(slot);
                return;
            }
            rewrite_attributes(node);
        }
        rewrite_children(node);
        if (node.expr) {
            rewrite_expr(*node.expr);
        }
    }

    void rewrite_attributes(JsxNode& node) {
        for (JsxAttribute& attribute : node.attributes) {
            if (!attribute.expr) {
                continue;
            }
            if (mentions(*attribute.expr, ctx_.errors_name)) {
                fail("`" + ctx_.errors_name + "` is read in an attribute", attribute.span,
                     "the Field shows its own error text and styling");
            }
            rewrite_expr(*attribute.expr);
        }
    }

    // The `{...register("x")}` spread of an element, or null.
    JsxAttribute* registered(JsxNode& node) {
        for (JsxAttribute& attribute : node.attributes) {
            if (attribute.kind == JsxAttrKind::Spread && attribute.expr &&
                is_call_of(*attribute.expr, ctx_.register_name)) {
                return &attribute;
            }
        }
        return nullptr;
    }

    // The rules a `register(name, options)` / Controller `rules` object carries.
    void read_options(const Expr& options, FieldSpec& spec, const std::string& name) {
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
                ctx_.sink->report(kCode, Severity::Warning,
                                  "`" + member.key + "` of field `" + name +
                                      "` has no rule matrix form; it is dropped",
                                  member.value->span, "it is checked on the server only");
            }
        }
    }

    FieldSpec* claim(const std::string& name, const Span& span) {
        for (const FieldSpec& existing : ctx_.fields) {
            if (existing.name == name) {
                fail("two inputs register the field `" + name + "`", span,
                     "field names are stable paths and must be unique");
                return nullptr;
            }
        }
        FieldSpec spec;
        spec.name = name;
        if (FieldSpec* known = ctx_.schema.find(name)) {
            spec = *known;
        }
        for (const auto& [key, value] : ctx_.defaults) {
            if (key == name) {
                spec.initial = value;
            }
        }
        ctx_.fields.push_back(std::move(spec));
        return &ctx_.fields.back();
    }

    // `open` receives the codemod spelling of the Field's opening tag (empty on failure).
    JsxPtr make_field(const std::string& name, const Expr* options, JsxPtr widget, const Span& span,
                      std::string& open) {
        FieldSpec* spec = claim(name, span);
        if (spec == nullptr) {
            return widget;
        }
        if (options != nullptr && options->kind == ExprKind::Object) {
            read_options(*options, *spec, name);
        }
        JsxPtr field = make_element("Field", span);
        field->attributes.push_back(string_attribute("name", name, span));
        if (spec->has_required) {
            JsxAttribute flag;
            flag.name = "required";
            flag.name_span = span;
            flag.span = span;
            flag.kind = JsxAttrKind::Flag;
            field->attributes.push_back(std::move(flag));
        }
        if (!spec->validators.empty()) {
            field->attributes.push_back(
                expression_attribute("validators", string_array(spec->validators, span), span));
        }
        for (const auto& [mirrored, state] : ctx_.mirrors) {
            if (mirrored == name) {
                field->attributes.push_back(expression_attribute(
                    "onValidate", make_identifier(mirror_handler(state), span), span));
            }
        }
        std::string setter;
        for (const auto& [mirrored, state] : ctx_.mirrors) {
            if (mirrored == name) {
                setter = mirror_handler(state);
            }
        }
        open = field_open_text(*spec, setter);
        field->children.push_back(std::move(widget));
        return field;
    }

    // `span` widened back over the blanks before it, so a deleted attribute leaves no gap.
    [[nodiscard]] Span with_blanks_before(const Span& span) const {
        std::uint32_t from = span.offset;
        const std::string_view text = source();
        while (from > 0 && from <= text.size() &&
               (text[from - 1] == ' ' || text[from - 1] == '\t')) {
            --from;
        }
        return Span{from, span.end() - from};
    }

    bool text_widget(const JsxNode& node) const {
        if (node.tag == "textarea" || node.tag == "TextArea" || node.tag == "TextInput") {
            return true;
        }
        if (node.tag != "input") {
            return false;
        }
        for (const JsxAttribute& attribute : node.attributes) {
            if (attribute.name == "type" && attribute.kind == JsxAttrKind::String &&
                (attribute.string_value == "checkbox" || attribute.string_value == "radio" ||
                 attribute.string_value == "file" || attribute.string_value == "range")) {
                return false;
            }
        }
        return true;
    }

    void convert_input(JsxPtr& slot) {
        JsxNode& node = *slot;
        JsxAttribute* spread = registered(node);
        const Expr& call = *spread->expr;
        const std::string name = call.operands.size() > 1 ? source_text(*call.operands[1]) : "";
        if (name.empty()) {
            fail("`register` needs a string-literal field name", node.span,
                 "write register(\"email\")");
            return;
        }
        if (!text_widget(node)) {
            fail("`register` on `" + node.tag +
                     "` is not a text input; the generated form "
                     "binding wires text edits only",
                 node.span, "use a text input, or keep the control outside the form state");
            return;
        }
        const Expr* options = call.operands.size() > 2 ? call.operands[2].get() : nullptr;
        const Span span = node.span;
        const Span spread_span = spread->span;
        const ExprPtr keep_call = std::move(spread->expr); // `options` points into it
        std::erase_if(node.attributes,
                      [](const JsxAttribute& a) { return a.kind == JsxAttrKind::Spread; });
        // A spread of `register` was the only one allowed; other attributes stay on the widget.
        rewrite_attributes(node);
        std::string open;
        slot = make_field(name, options, std::move(slot), span, open);
        if (!open.empty()) {
            record(Span{span.offset, 0}, open);
            record(with_blanks_before(spread_span), "");
            record(Span{span.end(), 0}, "</Field>");
        }
    }

    void convert_controller(JsxPtr& slot) {
        JsxNode& node = *slot;
        const JsxAttribute* name_attr = find_attribute(node, "name");
        const JsxAttribute* render = find_attribute(node, "render");
        if (name_attr == nullptr || name_attr->kind != JsxAttrKind::String || render == nullptr ||
            !render->expr || render->expr->kind != ExprKind::Arrow) {
            fail("`Controller` needs a literal `name` and a `render` arrow", node.span,
                 "write <Controller name=\"x\" control={control} render={({ field }) => <input "
                 "{...field} />} />");
            return;
        }
        Expr& arrow = *render->expr;
        Expr* body = arrow.operands.size() == 1 ? arrow.operands[0].get() : nullptr;
        if (body != nullptr && body->kind == ExprKind::Return && !body->operands.empty()) {
            body = body->operands[0].get();
        }
        if (body == nullptr || body->kind != ExprKind::Jsx || !body->jsx ||
            body->jsx->kind != JsxKind::Element) {
            fail("the `render` of a Controller must return one element", node.span);
            return;
        }
        std::string field_name = "field";
        for (const ParamBinding& binding : arrow.param_pattern) {
            if (binding.key == "field") {
                field_name = binding.local;
            } else {
                fail("`" + binding.key + "` of a Controller render is not supported", node.span,
                     "only { field } is lowered; the Field shows the error");
            }
        }
        JsxPtr widget = std::move(body->jsx);
        std::vector<Span> removed;
        std::erase_if(widget->attributes, [&](const JsxAttribute& attribute) {
            const bool field_read =
                attribute.kind == JsxAttrKind::Spread
                    ? attribute.expr && attribute.expr->kind == ExprKind::Identifier &&
                          attribute.expr->text == field_name
                    : attribute.expr && attribute.expr->kind == ExprKind::Member &&
                          !attribute.expr->operands.empty() && attribute.expr->operands[0] &&
                          attribute.expr->operands[0]->kind == ExprKind::Identifier &&
                          attribute.expr->operands[0]->text == field_name;
            if (field_read) {
                removed.push_back(attribute.span);
            }
            return field_read;
        });
        const Span widget_span = widget->span;
        if (!text_widget(*widget)) {
            fail("a Controller around `" + widget->tag +
                     "` is not a text input; the generated "
                     "form binding wires text edits only",
                 node.span, "wrap a text input");
            return;
        }
        rewrite_attributes(*widget);
        const JsxAttribute* rules = find_attribute(node, "rules");
        const Span span = node.span;
        std::string open;
        slot = make_field(name_attr->string_value, rules != nullptr ? rules->expr.get() : nullptr,
                          std::move(widget), span, open);
        if (!open.empty() && ctx_.edits != nullptr) {
            record(span, open + cut_text(source(), widget_span, std::move(removed)) + "</Field>");
        }
    }

    Expr* named_handler(const std::string& name) {
        for (Statement& statement : item_.body) {
            if (statement.kind == StatementKind::Const && statement.names.size() == 1 &&
                statement.names[0] == name && statement.init &&
                statement.init->kind == ExprKind::Arrow) {
                return statement.init.get();
            }
        }
        return nullptr;
    }

    void convert_form(JsxPtr& slot) {
        JsxNode& node = *slot;
        JsxAttribute* submit = find_attribute(node, "onSubmit");
        Expr& call = *submit->expr;
        const Span span = node.span;
        if (ctx_.submit_seen) {
            fail("a component can hold one form of `useForm`", span);
            return;
        }
        if (call.operands.size() != 2) {
            fail("`handleSubmit` takes one handler (the invalid-handler form is not lowered)", span,
                 "write handleSubmit(onSubmit)");
            return;
        }
        ExprPtr handler = std::move(call.operands[1]);
        Expr* arrow = handler->kind == ExprKind::Arrow        ? handler.get()
                      : handler->kind == ExprKind::Identifier ? named_handler(handler->text)
                                                              : nullptr;
        if (arrow == nullptr) {
            fail("the handler of `handleSubmit` must be an arrow or the name of one declared in "
                 "the component",
                 span);
            return;
        }
        ctx_.submit_seen = true;
        rewrite_data_reads(*arrow, ctx_);
        const Span submit_span = submit->span;
        const Span handler_span = handler->span;
        const Span tag_span = node.tag_span;
        const Span form_span = node.span;
        std::vector<Span> other_attrs;
        std::string other_text;
        for (const JsxAttribute& attribute : node.attributes) {
            if (attribute.name != "onSubmit" && ctx_.edits != nullptr) {
                other_attrs.push_back(attribute.span);
                other_text += " " + std::string(source().substr(attribute.span.offset,
                                                                attribute.span.length));
            }
        }
        std::erase_if(node.attributes, [](const JsxAttribute& a) { return a.name == "onSubmit"; });
        rewrite_children(node);
        std::vector<JsxPtr> children = std::move(node.children);
        node.children.clear();
        // The rest of the `<form>` attributes ride a container View inside the Form's slot.
        JsxPtr form = make_element("Form", span);
        std::vector<std::string> seeds;
        for (const FieldSpec& field : ctx_.fields) {
            seeds.push_back(field.name + "=" + field.initial.value_or(""));
        }
        const bool wrapped = !node.attributes.empty();
        if (ctx_.edits != nullptr) {
            record(tag_span, "Form");
            record(Span{submit_span.offset, handler_span.offset - submit_span.offset},
                   form_attrs_text(ctx_, seeds));
            record(Span{handler_span.end(), submit_span.end() - handler_span.end()}, "}");
            std::string closing = "</Form>";
            if (wrapped) {
                for (const Span& attribute : other_attrs) {
                    record(with_blanks_before(attribute), "");
                }
                std::uint32_t open_end = submit_span.end();
                for (const Span& attribute : other_attrs) {
                    open_end = std::max(open_end, attribute.end());
                }
                while (open_end < source().size() && source()[open_end] != '>') {
                    ++open_end;
                }
                record(Span{open_end + 1, 0}, "<View" + other_text + ">");
                closing = "</View></Form>";
            }
            const std::string_view whole = source().substr(form_span.offset, form_span.length);
            if (const std::size_t close = whole.rfind("</form>"); close != std::string_view::npos) {
                record(Span{form_span.offset + static_cast<std::uint32_t>(close), 7}, closing);
            }
        }
        form->attributes.push_back(
            expression_attribute("initial", string_array(seeds, span), span));
        form->attributes.push_back(expression_attribute("onSubmit", std::move(handler), span));
        form->attributes.push_back(
            expression_attribute("validateOnSubmit", make_boolean(true, span), span));
        if (!ctx_.reset_state.empty()) {
            form->attributes.push_back(
                expression_attribute("resetKey", make_identifier(ctx_.reset_state, span), span));
        }
        for (const FlagState& flag : ctx_.flags) {
            form->attributes.push_back(
                expression_attribute(flag.prop, make_identifier(flag.handler, span), span));
        }
        if (node.attributes.empty()) {
            form->children = std::move(children);
        } else {
            JsxPtr box = make_element("View", span);
            box->attributes = std::move(node.attributes);
            box->children = std::move(children);
            form->children.push_back(std::move(box));
        }
        slot = std::move(form);
    }

    ModuleItem& item_;
    FormContext& ctx_;
};

} // namespace

bool rewrite_form_jsx(ModuleItem& item, FormContext& context) {
    Rewriter rewriter(item, context);
    rewriter.run();
    return !context.failed;
}

} // namespace tessera::compiler::jsx::shim::forms
