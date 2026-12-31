// SPDX-License-Identifier: MIT

// The react-hook-form calls of a component body that change or read the form
// (docs/specs/forms-bridge-v1.md section 10.4), lowered onto component state:
//
//   reset()            ->  setTsrFormResetKey(tsrFormResetKey + 1)
//   reset({ a: x })    ->  setTsrFormResetValues([`a=${x}`]); then the same key bump
//   setValue("a", x)   ->  setTsrValue_a(`${x}`)        (the Field's `formValue` carries it over)
//   trigger()          ->  setTsrFormValidateKey(tsrFormValidateKey + 1)
//   trigger("a")       ->  setTsrTrigger_a(tsrTrigger_a + 1)
//   useWatch({ name }) ->  the field's mirror state, as `watch("a")`
//
// The generated form binding reacts to the changed props, so no IR action exists for any of them.

#include "shim_forms_build.hpp"
#include "shim_walk.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim::forms {
namespace {

constexpr std::string_view kCode = "TESSERA_FORMS_UNSUPPORTED";

ExprPtr prefixed_value(const std::string& prefix, ExprPtr value, const Span& span) {
    if (value->kind == ExprKind::Null) {
        return make_string(prefix, span);
    }
    if (const auto text = literal_text(*value)) {
        return make_string(prefix + *text, span);
    }
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Template;
    expr->span = span;
    expr->template_strings = {prefix, std::string()};
    expr->height = value->height + 1;
    expr->operands.push_back(std::move(value));
    return expr;
}

class Actions {
public:
    explicit Actions(FormContext& context)
        : ctx_(context) {}

    bool operator()(JsxNode&) const {
        return true;
    }

    bool operator()(Expr& expr) {
        if (expr.kind == ExprKind::Arrow || expr.kind == ExprKind::Block) {
            expand_statements(expr);
            return true;
        }
        if (is_call_of(expr, ctx_.reset_name)) {
            if (expr.operands.size() == 1) {
                bump(expr, ctx_.reset_setter, ctx_.reset_state);
                return false;
            }
            fail("`reset(values)` must be a statement of its own", expr.span);
            return false;
        }
        if (is_call_of(expr, ctx_.set_value_name)) {
            set_value(expr);
            return true;
        }
        if (is_call_of(expr, ctx_.trigger_name)) {
            fail("`trigger` must be a statement of its own; its result is not available", expr.span,
                 "write trigger(); and read the errors the Fields show");
            return false;
        }
        if (expr.kind == ExprKind::Identifier &&
            (expr.text == ctx_.reset_name || expr.text == ctx_.set_value_name ||
             expr.text == ctx_.trigger_name)) {
            fail("`" + expr.text + "` must be called", expr.span);
        }
        return true;
    }

private:
    void fail(const std::string& message, const Span& span, const std::string& hint = {}) {
        ctx_.sink->error(kCode, message, span, hint);
        ctx_.failed = true;
    }

    [[nodiscard]] std::string source_of(const Span& span) const {
        return std::string(ctx_.edits->source.substr(span.offset, span.length));
    }

    // `setter(state + 1)`, in place of `expr`.
    void bump(Expr& expr, const std::string& setter, const std::string& state) {
        const Span span = expr.span;
        if (ctx_.edits != nullptr) {
            ctx_.edits->replace(span, setter + "(" + state + " + 1)");
        }
        rewrite_bump(expr, setter, state, span);
    }

    static void rewrite_bump(Expr& expr, const std::string& setter, const std::string& state,
                             const Span& span) {
        std::vector<ExprPtr> sum;
        sum.push_back(make_identifier(state, span));
        sum.push_back(make_number(1, "1", span));
        auto call = make_call(setter, span);
        call->operands.push_back(make_operator(ExprKind::Binary, "+", std::move(sum), span));
        call->height = 4;
        expr = std::move(*call);
    }

    static ExprPtr bump_call(const std::string& setter, const std::string& state,
                             const Span& span) {
        auto call = make_call(setter, span);
        rewrite_bump(*call, setter, state, span);
        return call;
    }

    // Statement position: an operand of a block body or of an arrow, where one call may become two.
    void expand_statements(Expr& body) {
        for (std::size_t index = 0; index < body.operands.size(); ++index) {
            if (!body.operands[index]) {
                continue;
            }
            Expr& statement = *body.operands[index];
            if (is_call_of(statement, ctx_.trigger_name)) {
                trigger(statement);
                continue;
            }
            if (!is_call_of(statement, ctx_.reset_name) || statement.operands.size() == 1) {
                continue;
            }
            std::vector<ExprPtr> pairs;
            std::vector<std::string> texts;
            if (statement.operands.size() != 2 || !statement.operands[1] ||
                statement.operands[1]->kind != ExprKind::Object ||
                !read_values(*statement.operands[1], {}, pairs, texts)) {
                fail("`reset(values)` needs an object literal of field values", statement.span,
                     "write reset({ name: user.name })");
                continue;
            }
            const Span span = statement.span;
            ctx_.reset_values = true;
            if (ctx_.edits != nullptr) {
                std::string list;
                for (const std::string& text : texts) {
                    list += (list.empty() ? "" : ", ") + text;
                }
                const bool concise = body.kind == ExprKind::Arrow && !body.arrow_block_body;
                const std::string both = std::string(kResetValuesSetter) + "([" + list + "]); " +
                                         ctx_.reset_setter + "(" + ctx_.reset_state + " + 1)";
                ctx_.edits->replace(span, concise ? "{ " + both + "; }" : both);
            }
            auto array = std::make_unique<Expr>();
            array->kind = ExprKind::Array;
            array->span = span;
            array->height = 2;
            for (ExprPtr& pair : pairs) {
                array->height = std::max(array->height, pair->height + 1);
                array->operands.push_back(std::move(pair));
            }
            auto store = make_call(kResetValuesSetter, span);
            store->height = array->height + 1;
            store->operands.push_back(std::move(array));
            const std::uint32_t height = store->height;
            if (body.kind == ExprKind::Arrow) {
                body.arrow_block_body = true;
            }
            body.height = std::max(body.height, height + 1);
            body.operands[index] = std::move(store);
            body.operands.insert(body.operands.begin() + static_cast<std::ptrdiff_t>(index) + 1,
                                 bump_call(ctx_.reset_setter, ctx_.reset_state, span));
            ++index;
        }
    }

    // `{ a: x, b: { c: 1 } }` as `a=x`, `b.c=1`, with the codemod spelling of each.
    bool read_values(Expr& object, const std::string& prefix, std::vector<ExprPtr>& pairs,
                     std::vector<std::string>& texts) {
        if (object.spread_base || !object.spread_parts.empty()) {
            return false;
        }
        for (ObjectProperty& member : object.properties) {
            if (!member.value) {
                return false;
            }
            const std::string path = prefix.empty() ? member.key : prefix + "." + member.key;
            if (member.value->kind == ExprKind::Object) {
                if (!read_values(*member.value, path, pairs, texts)) {
                    return false;
                }
                continue;
            }
            const Span span = member.value->span;
            ctx_.named.emplace_back(path, span);
            const std::string head = path + "=";
            if (ctx_.edits != nullptr) {
                const auto text = literal_text(*member.value);
                texts.push_back(text ? js_string(head + *text)
                                     : "`" + head + "${" + source_of(span) + "}`");
            }
            pairs.push_back(prefixed_value(head, std::move(member.value), span));
        }
        return true;
    }

    void set_value(Expr& call) {
        if (call.operands.size() < 3 || !call.operands[1] ||
            call.operands[1]->kind != ExprKind::String || !call.operands[2] ||
            call.operands[2]->kind == ExprKind::Object ||
            call.operands[2]->kind == ExprKind::Array) {
            fail("`setValue` needs a literal field name and a single value", call.span,
                 "write setValue(\"email\", value)");
            return;
        }
        if (call.operands.size() > 3) {
            ctx_.sink->report(kCode, Severity::Warning,
                              "the options of `setValue` are ignored: the field is validated, and "
                              "dirty when it differs from its default",
                              call.span);
        }
        const std::string field = call.operands[1]->text;
        const Span span = call.span;
        ctx_.named.emplace_back(field, span);
        ctx_.pushed.insert(field);
        const std::string state = add_mirror(ctx_, field);
        ExprPtr value = std::move(call.operands[2]);
        if (ctx_.edits != nullptr) {
            const auto text = literal_text(*value);
            ctx_.edits->replace(
                span, mirror_setter(state) + "(" +
                          (text ? js_string(*text) : "`${" + source_of(value->span) + "}`") + ")");
        }
        auto set = make_call(mirror_setter(state), span);
        ExprPtr spelled = prefixed_value({}, std::move(value), span);
        set->height = spelled->height + 1;
        set->operands.push_back(std::move(spelled));
        call = std::move(*set);
    }

    void trigger(Expr& call) {
        if (call.operands.size() == 1) {
            ctx_.validate_key = true;
            bump(call, std::string(kValidateKeySetter), std::string(kValidateKeyState));
            return;
        }
        if (call.operands.size() != 2 || !call.operands[1] ||
            call.operands[1]->kind != ExprKind::String) {
            fail("`trigger` takes nothing or one literal field name", call.span,
                 "write trigger() or trigger(\"email\")");
            return;
        }
        const std::string field = call.operands[1]->text;
        ctx_.named.emplace_back(field, call.span);
        ctx_.triggered.insert(field);
        bump(call, mirror_setter(trigger_name(field)), trigger_name(field));
    }

    FormContext& ctx_;
};

// `const x = useWatch({ control, name: "a" })` becomes a read of the field's mirror.
void rewrite_use_watch(ModuleItem& item, FormContext& ctx) {
    if (ctx.locals.use_watch.empty()) {
        return;
    }
    for (Statement& statement : item.body) {
        if (!statement.init || !is_call_of(*statement.init, ctx.locals.use_watch)) {
            continue;
        }
        const Expr& call = *statement.init;
        const Expr* options = call.operands.size() == 2 ? call.operands[1].get() : nullptr;
        const Expr* name = options != nullptr && options->kind == ExprKind::Object
                               ? property(*options, "name")
                               : nullptr;
        if (statement.kind != StatementKind::Const || statement.names.size() != 1 ||
            name == nullptr || name->kind != ExprKind::String) {
            ctx.sink->error(kCode, "`useWatch` reads one literal field name into a const",
                            statement.span,
                            "write const email = useWatch({ control, name: \"email\" });");
            ctx.failed = true;
            continue;
        }
        const Span at = statement.init->span;
        const std::string field = name->text;
        ctx.named.emplace_back(field, at);
        statement.init = read_mirror(ctx, field, at);
    }
}

} // namespace

void rewrite_form_actions(ModuleItem& item, FormContext& context) {
    rewrite_use_watch(item, context);
    Actions actions(context);
    walk_item(item, actions);
}

} // namespace tessera::compiler::jsx::shim::forms
