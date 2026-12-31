// SPDX-License-Identifier: MIT

// The react-hook-form shim pass (docs/specs/forms-and-validation-v1.md section 10.4, ADR-107
// follow-up): the `useForm` statement of a component and everything that hangs on it.
//
//   const { register, handleSubmit, reset, formState: { errors, isDirty } } = useForm({
//     resolver: zodResolver(schema), defaultValues: { name: "" } });
//
// becomes states, `<Form>`/`<Field>` JSX (shim_forms_jsx.cpp) and handler rewrites:
//
//   * `isDirty`, `isSubmitting`, `isSubmitted`, `isValid`, `submitCount` stay the names the author
//     wrote, now states that the Form's callback props set (the generated binding reports them);
//   * `reset()` in a handler becomes `setResetKey(resetKey + 1)`: the Form resets whenever its
//     `resetKey` prop changes, so no new IR action exists;
//   * `data.x` in the `handleSubmit` handler reads a state mirror of the field, kept by the Field's
//     `onValidate` (a number field reads it through `parseIntOr`).
//
// The output is ordinary subset code; the zod schema is read as data into `validators` entries and
// is never evaluated.

#include "shim_forms_build.hpp"
#include "shim_walk.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace forms {
namespace {

constexpr std::string_view kCode = "TESSERA_FORMS_UNSUPPORTED";

Statement make_state(const std::string& state, const std::string& setter, const char* type,
                     ExprPtr initial, const Span& span) {
    auto call = make_call("useState", span);
    call->type_args.push_back(name_type(type, span));
    call->height = std::max(call->height, initial->height + 1);
    call->operands.push_back(std::move(initial));
    Statement cell = make_const(state, std::move(call), span);
    cell.names.push_back(setter);
    cell.array_pattern = true;
    return cell;
}

struct Pass {
    Module& module;
    DiagnosticSink& sink;
    const FormsLocals& locals;
    std::set<std::string> consumed_schemas;
    FormsEdits* edits = nullptr;

    void fail(const std::string& message, const Span& span, const std::string& hint = {}) {
        sink.error(kCode, message, span, hint);
    }

    const Expr* find_schema(const std::string& name) {
        for (const ModuleItem& item : module.items) {
            if (item.kind == ItemKind::Const && item.name == name && item.init) {
                return item.init.get();
            }
        }
        return nullptr;
    }

    // `defaultValues: { a: "", b: { c: 1 } }` as ordered dotted pairs.
    void read_defaults(const Expr& object, const std::string& prefix, FormContext& ctx) {
        for (const ObjectProperty& member : object.properties) {
            if (!member.value) {
                continue;
            }
            const std::string path = prefix.empty() ? member.key : prefix + "." + member.key;
            if (member.value->kind == ExprKind::Object) {
                read_defaults(*member.value, path, ctx);
            } else if (const auto text = literal_text(*member.value)) {
                ctx.defaults.emplace_back(path, *text);
                if (member.value->kind == ExprKind::Number) {
                    ctx.defaults_numeric.insert(path);
                    if (text->find('.') != std::string::npos) {
                        ctx.defaults_decimal.insert(path);
                    }
                } else if (member.value->kind == ExprKind::Boolean) {
                    ctx.defaults_boolean.insert(path);
                }
            } else {
                fail("a `defaultValues` entry must be a string, number or boolean literal",
                     member.value->span);
            }
        }
    }

    bool read_options(const Expr& options, FormContext& ctx) {
        for (const ObjectProperty& member : options.properties) {
            if (!member.value) {
                continue;
            }
            if (member.key == "defaultValues" && member.value->kind == ExprKind::Object) {
                read_defaults(*member.value, {}, ctx);
            } else if (member.key == "resolver") {
                const Expr& call = *member.value;
                const Expr* schema = nullptr;
                if (is_call_of(call, locals.zod_resolver) && call.operands.size() == 2 &&
                    call.operands[1] && call.operands[1]->kind == ExprKind::Identifier) {
                    schema = find_schema(call.operands[1]->text);
                    consumed_schemas.insert(call.operands[1]->text);
                }
                if (schema == nullptr || !read_zod_schema(*schema, locals.z, sink, ctx.schema)) {
                    fail("`resolver` must be `zodResolver(schema)` of a `z.object` declared in "
                         "this file",
                         member.value->span);
                    return false;
                }
            } else if (member.key == "mode" || member.key == "reValidateMode") {
                sink.report(kCode, Severity::Warning,
                            "`" + member.key +
                                "` is ignored: the generated form validates on "
                                "blur and submit (forms v1 section 2)",
                            member.value->span);
            } else {
                fail("`useForm` option `" + member.key + "` is not supported", member.value->span,
                     "supported: resolver, defaultValues, mode, reValidateMode");
                return false;
            }
        }
        return true;
    }

    bool read_pattern(const Statement& statement, FormContext& ctx) {
        static const std::map<std::string, std::pair<std::string, bool>> kFlags{
            {"isDirty", {"onDirty", false}},          {"isSubmitting", {"onSubmitting", false}},
            {"isSubmitted", {"onSubmitted", false}},  {"isValid", {"onValid", false}},
            {"submitCount", {"onSubmitCount", true}},
        };
        for (const PatternBinding& binding : statement.object_pattern) {
            if (binding.key == "register") {
                ctx.register_name = binding.local;
            } else if (binding.key == "handleSubmit") {
                ctx.handle_name = binding.local;
            } else if (binding.key == "reset") {
                ctx.reset_name = binding.local;
            } else if (binding.key == "watch") {
                ctx.watch_name = binding.local;
            } else if (binding.key == "getValues") {
                ctx.values_name = binding.local;
            } else if (binding.key == "control") {
                ctx.control_name = binding.local;
            } else if (binding.key == "formState" && !binding.nested.empty()) {
                for (const PatternBinding& inner : binding.nested) {
                    if (inner.key == "errors") {
                        ctx.errors_name = inner.local;
                    } else if (const auto flag = kFlags.find(inner.key); flag != kFlags.end()) {
                        ctx.flags.push_back({flag->second.first,
                                             inner.local,
                                             "setTsrForm_" + inner.local,
                                             {},
                                             flag->second.second});
                        ctx.flags.back().handler = "tsrFormOn_" + inner.local;
                    } else {
                        fail("`formState." + inner.key + "` is not supported", inner.span,
                             "supported: errors, isDirty, isSubmitting, isSubmitted, isValid, "
                             "submitCount");
                        return false;
                    }
                }
            } else {
                fail("`" + binding.key + "` of `useForm` is not supported", binding.span,
                     "supported: register, handleSubmit, reset, watch, getValues, control, "
                     "formState { errors, isDirty, isSubmitting, isSubmitted, isValid, submitCount "
                     "}");
                return false;
            }
        }
        return true;
    }

    // `reset()` -> `setKey(key + 1)`; any other use of the name is refused.
    void rewrite_resets(ModuleItem& item, FormContext& ctx) {
        if (ctx.reset_name.empty()) {
            return;
        }
        struct Visitor {
            FormContext& ctx;
            DiagnosticSink& sink;
            bool operator()(JsxNode&) const {
                return true;
            }
            bool operator()(Expr& expr) const {
                if (is_call_of(expr, ctx.reset_name)) {
                    if (expr.operands.size() != 1) {
                        sink.error(kCode, "`reset(values)` is not lowered", expr.span,
                                   "write reset(); the form returns to its defaultValues");
                        return false;
                    }
                    const Span span = expr.span;
                    if (ctx.edits != nullptr) {
                        ctx.edits->replace(span,
                                           ctx.reset_setter + "(" + ctx.reset_state + " + 1)");
                    }
                    expr.operands[0] = make_identifier(ctx.reset_setter, span);
                    std::vector<ExprPtr> sum;
                    sum.push_back(make_identifier(ctx.reset_state, span));
                    sum.push_back(make_number(1, "1", span));
                    expr.operands.push_back(
                        make_operator(ExprKind::Binary, "+", std::move(sum), span));
                    expr.height = 4;
                    return false;
                }
                if (expr.kind == ExprKind::Identifier && expr.text == ctx.reset_name) {
                    sink.error(kCode, "`reset` must be called as `reset()`", expr.span);
                }
                return true;
            }
        };
        Visitor visitor{ctx, sink};
        walk_item(item, visitor);
    }

    void rewrite_component(ModuleItem& item) {
        std::size_t index = 0;
        while (index < item.body.size()) {
            const Statement& candidate = item.body[index];
            if (candidate.init && is_call_of(*candidate.init, locals.use_form)) {
                break;
            }
            ++index;
        }
        if (index == item.body.size()) {
            return;
        }
        const Statement& statement = item.body[index];
        const Span span = statement.span;
        FormContext ctx;
        ctx.sink = &sink;
        ctx.edits = edits;
        ctx.locals = locals;
        const Expr& call = *statement.init;
        if (statement.kind != StatementKind::Const || statement.object_pattern.empty() ||
            statement.array_pattern || call.operands.size() > 2) {
            fail("`useForm` is not written in its accepted form", span,
                 "write const { register, handleSubmit, formState: { errors } } = useForm({ ... "
                 "});");
            return;
        }
        if (!read_pattern(statement, ctx) || (call.operands.size() == 2 && call.operands[1] &&
                                              (call.operands[1]->kind != ExprKind::Object ||
                                               !read_options(*call.operands[1], ctx)))) {
            return;
        }
        // The states stand where the hook was.
        std::vector<Statement> states;
        std::vector<std::string> state_texts;
        if (!ctx.reset_name.empty()) {
            ctx.reset_state = "tsrFormResetKey";
            ctx.reset_setter = "setTsrFormResetKey";
            states.push_back(make_state(ctx.reset_state, ctx.reset_setter, "int",
                                        make_number(0, "0", span), span));
            state_texts.push_back(state_text(ctx.reset_state, ctx.reset_setter, "int", "0"));
        }
        for (const FlagState& flag : ctx.flags) {
            states.push_back(make_state(
                flag.state, flag.setter, flag.count ? "int" : "boolean",
                flag.count ? make_number(0, "0", span) : make_boolean(false, span), span));
            state_texts.push_back(state_text(flag.state, flag.setter,
                                             flag.count ? "int" : "boolean",
                                             flag.count ? "0" : "false"));
            const char* kind = flag.count ? "count" : "flag";
            states.push_back(make_handler_statement(flag.handler, flag.setter, kind, span));
            state_texts.push_back(handler_text(flag.handler, flag.setter, kind));
        }
        rewrite_resets(item, ctx);
        rewrite_field_reads(item, ctx);
        if (ctx.failed) {
            return;
        }
        if (!rewrite_form_jsx(item, ctx)) {
            return;
        }
        if (!ctx.submit_seen && !ctx.fields.empty()) {
            fail("the fields registered here need a `<form onSubmit={handleSubmit(fn)}>` around "
                 "them",
                 span);
            return;
        }
        for (const auto& [field, state] : ctx.mirrors) {
            const bool registered = std::ranges::any_of(
                ctx.fields, [&](const FieldSpec& spec) { return spec.name == field; });
            if (!registered) {
                fail("the component reads `" + field + "`, which no input registers", span);
                return;
            }
            const FieldSpec& spec = *std::ranges::find_if(
                ctx.fields, [&](const FieldSpec& candidate) { return candidate.name == field; });
            states.push_back(make_state(state, mirror_setter(state), "string",
                                        make_string(spec.initial.value_or(""), span), span));
            state_texts.push_back(state_text(state, mirror_setter(state), "string",
                                             js_string(spec.initial.value_or(""))));
            states.push_back(
                make_handler_statement(mirror_handler(state), mirror_setter(state), "text", span));
            state_texts.push_back(
                handler_text(mirror_handler(state), mirror_setter(state), "text"));
        }
        if (ctx.edits != nullptr) {
            // The states stand where the hook was, one per line at its indentation.
            const std::string_view source = ctx.edits->source;
            std::size_t line = span.offset;
            while (line > 0 && source[line - 1] != '\n') {
                --line;
            }
            const std::string indent(source.substr(line, span.offset - line));
            std::string joined;
            for (std::size_t at = 0; at < state_texts.size(); ++at) {
                joined += (at == 0 ? "" : "\n" + indent) + state_texts[at];
            }
            ctx.edits->replace(with_semicolon(source, span), joined);
        }
        item.body.erase(item.body.begin() + static_cast<std::ptrdiff_t>(index));
        item.body.insert(item.body.begin() + static_cast<std::ptrdiff_t>(index),
                         std::make_move_iterator(states.begin()),
                         std::make_move_iterator(states.end()));
        needs_state = true;
        needs_form = true;
    }

    // `import { Field } from "tessera-ui/Field"`, the same for `Form`, and `useState`, unless the
    // file has them.
    void add_imports() {
        const auto has = [&](std::string_view name) {
            return std::ranges::any_of(module.items, [&](const ModuleItem& item) {
                return item.kind == ItemKind::Import &&
                       std::ranges::any_of(item.names,
                                           [&](const ImportName& n) { return n.local() == name; });
            });
        };
        std::vector<std::pair<std::string, std::string>> wanted;
        if (needs_form && !has("Field")) {
            wanted.emplace_back("tessera-ui/Field", "Field");
        }
        if (needs_form && !has("Form")) {
            wanted.emplace_back("tessera-ui/Form", "Form");
        }
        if (needs_state && !has("useState")) {
            wanted.emplace_back("tessera", "useState");
        }
        for (const auto& [source, name] : wanted) {
            ModuleItem import;
            import.kind = ItemKind::Import;
            import.source = source;
            ImportName entry;
            entry.name = name;
            import.names.push_back(std::move(entry));
            module.items.insert(module.items.begin(), std::move(import));
        }
    }

    bool needs_state = false;
    bool needs_form = false;
};

} // namespace

} // namespace forms

void note_forms_import(FormsLocals& locals, std::string_view package, std::string_view name,
                       std::string_view local) {
    if (package == "react-hook-form") {
        (name == "useForm" ? locals.use_form : locals.controller) = std::string(local);
    } else if (package == "@hookform/resolvers/zod") {
        locals.zod_resolver = std::string(local);
    } else if (package == "zod") {
        locals.z = std::string(local);
    }
}

namespace {

// A spread of a call or a name that the pass above did not consume (`register` outside a form, an
// unsupported form that stopped the rewrite): the subset has no such spread.
void reject_leftover_spreads(Module& module, DiagnosticSink& sink) {
    struct Visitor {
        DiagnosticSink& sink;
        bool operator()(Expr&) const {
            return true;
        }
        bool operator()(JsxNode& node) const {
            for (const JsxAttribute& attribute : node.attributes) {
                if (attribute.kind == JsxAttrKind::Spread && attribute.expr &&
                    attribute.expr->kind == ExprKind::Call) {
                    sink.error("TESSERA_FORMS_UNSUPPORTED",
                               "a spread of a call is only accepted as react-hook-form's "
                               "`register(...)`, inside the "
                               "form the shim lowers",
                               attribute.span, "write the attributes out");
                }
            }
            return true;
        }
    };
    Visitor visitor{sink};
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            walk_item(item, visitor);
        }
    }
}

} // namespace

void rewrite_forms(Module& module, DiagnosticSink& sink, const FormsLocals& locals,
                   forms::FormsEdits* edits) {
    if (!locals.any()) {
        reject_leftover_spreads(module, sink);
        return;
    }
    forms::Pass pass{module, sink, locals, {}, edits};
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            pass.rewrite_component(item);
        }
    }
    std::erase_if(module.items, [&](const ModuleItem& item) {
        const bool consumed =
            item.kind == ItemKind::Const && pass.consumed_schemas.contains(item.name);
        if (consumed && edits != nullptr) {
            edits->replace(forms::with_line(edits->source, item.span), "");
        }
        return consumed;
    });
    pass.add_imports();
    reject_leftover_spreads(module, sink);
}

} // namespace tessera::compiler::jsx::shim
