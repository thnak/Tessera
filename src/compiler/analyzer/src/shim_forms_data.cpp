// SPDX-License-Identifier: MIT

// The handler half of the react-hook-form shim (docs/specs/forms-and-validation-v1.md section
// 10.4): the state mirrors a `handleSubmit` handler reads through `data.x`, and the arrows that
// the generated Form and Field call to keep the component's states current.

#include "shim_forms_build.hpp"
#include "shim_walk.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim::forms {
namespace {

constexpr std::string_view kCode = "TESSERA_FORMS_UNSUPPORTED";

} // namespace

std::string mirror_name(std::string_view field) {
    std::string out = "tsrValue_";
    for (const char c : field) {
        const bool word =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        out += word ? c : '_';
    }
    return out;
}

std::string mirror_setter(std::string_view state) {
    std::string out = "set";
    out +=
        static_cast<char>(state.empty() ? 'X' : std::toupper(static_cast<unsigned char>(state[0])));
    out.append(state.substr(1));
    return out;
}

std::string mirror_handler(std::string_view state) {
    return "tsrFormSet_" + std::string(state);
}

Statement make_handler_statement(std::string name, std::string setter, std::string_view kind,
                                 const Span& span) {
    return make_const(std::move(name), make_event_arrow(std::move(setter), kind, span), span);
}

ExprPtr make_event_arrow(std::string body_setter, std::string_view kind, const Span& span) {
    auto arrow = std::make_unique<Expr>();
    arrow->kind = ExprKind::Arrow;
    arrow->span = span;
    arrow->params.push_back("e");
    arrow->param_types.push_back(name_type("TextChangeEvent", span));
    ExprPtr value = member_of("e", "value", span);
    if (kind == "flag") {
        std::vector<ExprPtr> sides;
        sides.push_back(std::move(value));
        sides.push_back(make_string("1", span));
        value = make_operator(ExprKind::Binary, "===", std::move(sides), span);
    } else if (kind == "count") {
        auto parse = make_call("parseIntOr", span);
        parse->operands.push_back(std::move(value));
        parse->operands.push_back(make_number(0, "0", span));
        parse->height = 3;
        value = std::move(parse);
    }
    auto set = make_call(std::move(body_setter), span);
    set->height = std::max(set->height, value->height + 1);
    set->operands.push_back(std::move(value));
    arrow->height = set->height + 1;
    arrow->operands.push_back(std::move(set));
    return arrow;
}

namespace {

// `data.billing.city` or the destructured local of the handler's parameter.
struct DataReads {
    FormContext& ctx;
    std::string data;                          // the parameter name, or empty when destructured
    std::map<std::string, std::string> locals; // destructured local -> field key
    bool bad = false;

    ExprPtr read(const std::string& field, const Span& span) {
        const std::string state = add_mirror(ctx, field);
        const FieldSpec* spec = ctx.schema.find(field);
        ExprPtr cell = make_identifier(state, span);
        if (ctx.defaults_boolean.contains(field) || ctx.checkboxes.contains(field) ||
            (spec != nullptr && spec->boolean)) {
            std::vector<ExprPtr> sides;
            sides.push_back(std::move(cell));
            sides.push_back(make_string("true", span));
            return make_operator(ExprKind::Binary, "===", std::move(sides), span);
        }
        const bool decimal =
            ctx.defaults_decimal.contains(field) || (spec != nullptr && spec->decimal);
        if (!decimal && !ctx.defaults_numeric.contains(field) &&
            (spec == nullptr || !spec->numeric)) {
            return cell;
        }
        auto parse = make_call(decimal ? "parseFloatOr" : "parseIntOr", span);
        parse->operands.push_back(std::move(cell));
        parse->operands.push_back(make_number(0, decimal ? "0.0" : "0", span));
        parse->height = 3;
        return parse;
    }

    // The codemod spelling of a read, matching `read`.
    void record(const Span& at, const Expr& read_expr) {
        if (ctx.edits == nullptr) {
            return;
        }
        std::string text = read_expr.text;
        if (read_expr.kind == ExprKind::Call) {
            text = read_expr.operands[0]->text + "(" + read_expr.operands[1]->text + ", " +
                   read_expr.operands[2]->text + ")";
        } else if (read_expr.kind == ExprKind::Binary) {
            text = "(" + read_expr.operands[0]->text + " === \"true\")";
        }
        ctx.edits->replace(at, std::move(text));
    }

    void visit(ExprPtr& slot) {
        if (!slot) {
            return;
        }
        Expr& expr = *slot;
        if (expr.kind == ExprKind::Member || expr.kind == ExprKind::OptionalMember) {
            std::string path;
            const Expr* base = &expr;
            while (base != nullptr &&
                   (base->kind == ExprKind::Member || base->kind == ExprKind::OptionalMember) &&
                   !base->operands.empty() && base->text != "[]") {
                path = path.empty() ? base->text : base->text + "." + path;
                base = base->operands[0].get();
            }
            if (base != nullptr && base->kind == ExprKind::Identifier && !data.empty() &&
                base->text == data) {
                const Span at = expr.span;
                slot = read(path, at);
                record(at, *slot);
                return;
            }
        }
        if (expr.kind == ExprKind::Identifier) {
            if (!data.empty() && expr.text == data) {
                ctx.sink->error(kCode, "the submit handler uses `" + data + "` as a whole",
                                expr.span, "read one field at a time: " + data + ".email");
                bad = true;
            } else if (const auto local = locals.find(expr.text); local != locals.end()) {
                const Span at = expr.span;
                slot = read(local->second, at);
                record(at, *slot);
            }
            return;
        }
        for (ExprPtr& operand : expr.operands) {
            visit(operand);
        }
        for (ObjectProperty& member : expr.properties) {
            visit(member.value);
        }
    }
};

// `watch("x")` and `getValues("x")` read the mirror of one registered field, as `data.x` does.
struct FieldReads {
    DataReads& reads;
    bool operator()(JsxNode&) const {
        return true;
    }
    bool operator()(Expr& expr) const {
        FormContext& ctx = reads.ctx;
        const bool watch = !ctx.watch_name.empty() && is_call_of(expr, ctx.watch_name);
        const bool get = !ctx.values_name.empty() && is_call_of(expr, ctx.values_name);
        if (!watch && !get) {
            return true;
        }
        if (expr.operands.size() != 2 || !expr.operands[1] ||
            expr.operands[1]->kind != ExprKind::String) {
            ctx.sink->error(kCode, "a form value is read one named field at a time", expr.span,
                            watch ? "write watch(\"email\")" : "write getValues(\"email\")");
            reads.bad = true;
            return false;
        }
        const Span at = expr.span;
        const std::string field = expr.operands[1]->text;
        ExprPtr read = reads.read(field, at);
        reads.record(at, *read);
        expr = std::move(*read);
        return false;
    }
};

} // namespace

std::string trigger_name(std::string_view field) {
    return "tsrTrigger_" + mirror_name(field).substr(mirror_name({}).size());
}

std::string add_mirror(FormContext& context, const std::string& field) {
    std::string state = mirror_name(field);
    if (std::ranges::none_of(context.mirrors, [&](const auto& m) { return m.first == field; })) {
        context.mirrors.emplace_back(field, state);
    }
    return state;
}

ExprPtr read_mirror(FormContext& context, const std::string& field, const Span& at) {
    DataReads reads{context, {}, {}, false};
    ExprPtr read = reads.read(field, at);
    reads.record(at, *read);
    return read;
}

void rewrite_field_reads(ModuleItem& item, FormContext& context) {
    if (context.watch_name.empty() && context.values_name.empty()) {
        return;
    }
    DataReads reads{context, {}, {}, false};
    FieldReads visitor{reads};
    walk_item(item, visitor);
    if (reads.bad) {
        context.failed = true;
    }
}

void rewrite_data_reads(Expr& arrow, FormContext& context) {
    DataReads reads{context, {}, {}, false};
    if (arrow.params.size() == 1 && arrow.params[0] != "{}") {
        reads.data = arrow.params[0];
    }
    for (const ParamBinding& binding : arrow.param_pattern) {
        reads.locals[binding.local] = binding.key;
    }
    if (context.edits != nullptr && !arrow.params.empty() &&
        arrow.span.end() <= context.edits->source.size()) {
        const std::string_view text =
            context.edits->source.substr(arrow.span.offset, arrow.span.length);
        if (const std::size_t arrow_at = text.find("=>"); arrow_at != std::string_view::npos) {
            context.edits->replace(Span{arrow.span.offset, static_cast<std::uint32_t>(arrow_at)},
                                   "() ");
        }
    }
    arrow.params.clear();
    arrow.param_types.clear();
    arrow.param_pattern.clear();
    for (ExprPtr& operand : arrow.operands) {
        reads.visit(operand);
    }
    if (reads.bad) {
        context.failed = true;
    }
}

} // namespace tessera::compiler::jsx::shim::forms
