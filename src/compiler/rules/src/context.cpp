// SPDX-License-Identifier: MIT

// `createContext` and `useContext` in the static form ADR-066 item 5 proposes (issue #802):
//
//   type Theme = { accent: string };
//   const ThemeContext = createContext<Theme>({ accent: "blue" });   // module scope
//   const theme = useContext(ThemeContext);                          // in a component body
//
// The analyzer records what each wrote: ContextInfo for the module-scope consts (on
// AnalyzedModule, because the provider tree walk and every consumer read them) and
// ContextUseInfo for the component-body calls. Lowering turns a consumer into an IR environment
// entry that names its context; codegen resolves which ancestor provider's value each instance
// reads — or the context default when no ancestor provides one (the owner's decision for #802).

#include "expr_walk.hpp"
#include "reporter.hpp"
#include "tessera/compiler/rules/analyzed_module.hpp"

#include <optional>
#include <string>
#include <vector>

namespace tessera::compiler::rules {

using jsx::DiagnosticSink;
using jsx::Expr;
using jsx::ExprKind;

namespace {

constexpr std::string_view kForm = "TESSERA_REACT_CONTEXT_FORM";

std::optional<std::string> handler_param_type(const jsx::TypeNode& type) {
    if (type.kind != jsx::TypeKind::Name || !type.children.empty() || type.text.empty()) {
        return std::nullopt;
    }
    if (type.text == "string") {
        return std::string("string");
    }
    if (type.text == "boolean" || type.text == "bool") {
        return std::string("bool");
    }
    if (type.text == "int") {
        return std::string("int");
    }
    if (type.text == "float") {
        return std::string("float");
    }
    if (type.text == "double") {
        return std::string("double");
    }
    return std::nullopt;
}

// Issue #1612: a function type argument (`(href: string) => void`) spells a handler-valued
// context. Only a void return and scalar/string parameters are accepted.
std::optional<std::string> context_handler_type(const jsx::TypeNode& type, DiagnosticSink& sink,
                                                jsx::Span span) {
    if (type.kind != jsx::TypeKind::Function || type.children.empty() ||
        type.param_names.size() + 1 != type.children.size()) {
        return std::nullopt;
    }
    const jsx::TypeNode& result = *type.children.back();
    if (result.kind != jsx::TypeKind::Name || !result.children.empty() || result.text != "void") {
        sink.report(kForm, jsx::Severity::Error, "a handler-valued context must return `void`",
                    span, "write `createContext<(value: string) => void>(null)`", std::nullopt);
        return std::nullopt;
    }
    std::vector<std::string> params;
    for (std::size_t i = 0; i + 1 < type.children.size(); ++i) {
        if (!type.children[i]) {
            return std::nullopt;
        }
        std::optional<std::string> param = handler_param_type(*type.children[i]);
        if (!param) {
            sink.report(kForm, jsx::Severity::Error,
                        "a handler context parameter must be `int`, `float`, `double`, `bool` or "
                        "`string`",
                        type.children[i]->span, "use scalar or string handler parameters",
                        std::nullopt);
            return std::nullopt;
        }
        params.push_back(std::move(*param));
    }
    std::string out = "handler";
    if (!params.empty()) {
        out = "handler<";
        for (std::size_t i = 0; i < params.size(); ++i) {
            if (i != 0) {
                out += ',';
            }
            out += params[i];
        }
        out += '>';
    }
    return out;
}

// The IR type of the context value: the written name for a primitive, or a record name the module
// declares as an object type. An alias to an object keeps the alias's own name, which is what a
// record-typed prop or state cell does too (ADR-051: a record's identity is its name). An imported
// record alias (issue #1187 item 1) resolves to the declaring record's canonical name, which is
// the name the project's record table keys the type by, so a cross-file `createContext<R>(...)`
// over an `as`-aliased import lowers against the one record.
std::optional<std::string> context_ir_type(const jsx::Module& module, const std::string& written,
                                           DiagnosticSink& sink, jsx::Span span) {
    static constexpr std::string_view kPrimitives[] = {"bool",   "int",   "float",  "double",
                                                       "string", "color", "length", "node_ref"};
    for (const std::string_view primitive : kPrimitives) {
        if (written == primitive) {
            return std::string(primitive);
        }
    }
    for (const jsx::ModuleItem& item : module.items) {
        if (item.kind == jsx::ItemKind::TypeAlias && item.name == written && item.type &&
            item.type->kind == jsx::TypeKind::Object) {
            return written;
        }
    }
    for (const jsx::ImportedOutletType& imported : module.imported_outlet_types) {
        // Accept both spellings: the written local name (`Row as R` read as `R`) and the canonical
        // name the shim synthesized the context under (`createContext<Row>`), which is also the
        // record name the lowering keys by.
        if (imported.local == written || imported.canonical == written) {
            return imported.canonical;
        }
    }
    sink.report(kForm, jsx::Severity::Error,
                "`" + written + "` is not a type declared in this module", span,
                "declare `type " + written +
                    " = { ... };` beside the context, or import it from the file that declares it",
                std::nullopt);
    return std::nullopt;
}

// The value type a literal default names on its own, as `useState` infers one (`createContext(0)`
// is an `int`), or empty when the default needs `<T>`.
std::string literal_default_type(const Expr& expr) {
    switch (expr.kind) {
    case ExprKind::String:
        return "string";
    case ExprKind::Boolean:
        return "bool";
    case ExprKind::Number: {
        const bool hex = expr.text.starts_with("0x") || expr.text.starts_with("0X");
        return !hex && expr.text.find_first_of(".eE") != std::string::npos ? "double" : "int";
    }
    default:
        return {};
    }
}

} // namespace

void check_module_contexts(const jsx::Module& module, AnalyzedModule& out,
                           jsx::DiagnosticSink& sink) {
    const std::size_t local = module.items.size();
    for (std::size_t index = 0; index < local + module.imported_contexts.size(); ++index) {
        const jsx::ModuleItem& item =
            index < local ? module.items[index] : module.imported_contexts[index - local];
        if (item.kind != jsx::ItemKind::Const || !item.valid) {
            continue;
        }
        const Expr* call = item.init.get();
        if (call == nullptr || call->kind != ExprKind::Call ||
            callee_name(*call) != "createContext") {
            continue;
        }
        const auto reject = [&](const std::string& message, const std::string& note) {
            sink.report(kForm, jsx::Severity::Error, message, item.span, note, std::nullopt);
        };
        if (call->operands.size() != 2 || !call->operands[1]) {
            reject("`createContext` takes exactly one default value",
                   "write `const Ctx = createContext<Type>(default);`");
            continue;
        }
        std::optional<std::string> ir_type;
        std::string written =
            call->type_args.empty() ? literal_default_type(*call->operands[1]) : std::string{};
        if (written.empty() && (call->type_args.size() != 1 || call->type_args[0] == nullptr)) {
            reject("`createContext` needs its value type as an explicit argument",
                   "write `createContext<Type>(default);` — only a string, boolean or number "
                   "default names its own type");
            continue;
        }
        const jsx::TypeNode* type_arg = written.empty() ? call->type_args[0].get() : nullptr;
        if (type_arg == nullptr) {
            ir_type = written;
        } else if (type_arg->kind == jsx::TypeKind::Function) {
            ir_type = context_handler_type(*type_arg, sink, item.span);
            if (!ir_type) {
                continue;
            }
            written = *ir_type;
        } else if (type_arg->kind == jsx::TypeKind::Name && type_arg->children.empty() &&
                   !type_arg->text.empty()) {
            written = type_arg->text;
            ir_type = context_ir_type(module, written, sink, item.span);
        } else {
            reject("`createContext` needs a named or handler type as its value type",
                   "write `createContext<Theme>(default)` or "
                   "`createContext<(href: string) => void>(null)`");
            continue;
        }
        if (!ir_type) {
            continue; // the type diagnostic is already reported
        }
        ContextInfo info;
        info.item = index;
        info.name = item.name;
        info.type = written;
        info.ir_type = *ir_type;
        info.default_value = call->operands[1].get();
        info.span = item.span;
        out.contexts.push_back(std::move(info));
    }
}

void check_contexts(Context& ctx) {
    // ADR-066 item 5 runs before the placement rules so that its one symbol exists for the order
    // check, exactly as `check_reducers` does.
    const auto& body = ctx.item.body;
    for (std::size_t index = 0; index < body.size(); ++index) {
        const jsx::Statement& statement = body[index];
        if (!statement.init || callee_name(*statement.init) != "useContext") {
            continue;
        }
        const Expr& call = *statement.init;
        const auto reject = [&](const std::string& message, jsx::Span span,
                                const std::string& note) { ctx.error(kForm, message, span, note); };
        if (statement.kind != jsx::StatementKind::Const || statement.names.size() != 1) {
            reject("`useContext` binds one value: `const theme = useContext(ThemeContext);`",
                   statement.span, "read a field of the bound value where it is used");
            continue;
        }
        if (call.operands.size() != 2 || !call.operands[1] ||
            call.operands[1]->kind != ExprKind::Identifier) {
            reject("the argument of `useContext` must name a module-scope context", call.span,
                   "write `useContext(ThemeContext)` with `const ThemeContext = "
                   "createContext<...>(...)` in this module");
            continue;
        }
        const std::string& context = call.operands[1]->text;
        bool declared = false;
        if (ctx.module_contexts != nullptr) {
            for (const ContextInfo& candidate : *ctx.module_contexts) {
                if (candidate.name == context) {
                    declared = true;
                    break;
                }
            }
        }
        if (!declared) {
            reject("`" + context + "` is not a context declared in this module", call.span,
                   "write `const " + context +
                       " = createContext<...>(...);` at module scope, or use an environment hook "
                       "(`useTheme`, `useBreakpoint`) for an engine value");
            continue;
        }
        ContextUseInfo info;
        info.statement = index;
        info.name = statement.names.front();
        info.context = context;
        info.span = statement.span;
        // The value is an environment local: `theme.accent` resolves as `env::<name>.accent`, the
        // same dotted rule a hook's value reads, so the resolver needs the symbol. This runs
        // before the move into `context_uses`, which empties `info`.
        add_symbol(ctx, info.name, SymbolKind::Environment, statement.span, index);
        ctx.out.context_uses.push_back(std::move(info));
    }
}

} // namespace tessera::compiler::rules
