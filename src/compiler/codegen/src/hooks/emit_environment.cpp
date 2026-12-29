// SPDX-License-Identifier: MIT

#include "context_handlers.hpp"
#include "emit_environment.hpp"
#include "expr/emit_expr.hpp"
#include "tessera/compiler/ir/handler_type.hpp"

#include <algorithm>
#include <charconv>
#include <optional>
#include <string>

namespace tessera::compiler::codegen::internal {

bool has_environment(const ir::Component& component) {
    return !component.environment.empty();
}

bool check_environment_providers(const ir::Component& component, std::string& error) {
    for (const ir::Environment& env : component.environment) {
        const bool is_context = env.provider.rfind("context:", 0) == 0 && env.provider.size() > 8;
        const bool known = env.provider == "theme" || env.provider == "breakpoint" ||
                           env.provider == "reduced_motion" || env.provider == "media_query" ||
                           env.provider == "id";
        if (!is_context && !known) {
            error = "TESSERA_HOOK_PROVIDER_MISSING: environment `" + env.id + "` of component `" +
                    component.name + "` names provider `" + env.provider +
                    "`, which the engine does not provide";
            return false;
        }
    }
    return true;
}

std::string environment_cpp_type(const ir::Environment& env,
                                 std::span<const ir::RecordType> records) {
    // A `media_query` provider returns a boolean (does the query match this window?) and so does
    // `reduced_motion` (`useReducedMotion()`, #1316), so both fields are a `bool`; every other
    // engine provider today returns a string (the size class, the theme id, the `useId` value). A
    // future numeric provider would add its mapping here, which is why the type is a function
    // rather than a literal at the call site.
    if (env.provider == "media_query" || env.provider == "reduced_motion") {
        return "bool";
    }
    // ADR-066 item 5 (issue #802): a `context:` provider's value type is the context's, which may
    // name a declared record (`Theme`); the generated field is that struct. A primitive context
    // keeps the primitive's C++ form.
    if (env.provider.rfind("context:", 0) == 0) {
        // Issue #1612: a handler-carrying context is carried as its generated carrier struct,
        // defined in `<module>_types.hpp`.
        if (context_type_has_handlers(env.type, records)) {
            return context_carrier_name(env.provider.substr(8));
        }
        if (const std::optional<std::string> cpp = cpp_type(env.type, records)) {
            return *cpp;
        }
        return "std::string";
    }
    return "std::string";
}

namespace {

// The default of a `context:` provider (ADR-066 item 5, issue #802): the environment entry carries
// the `createContext` value as its argument, and the generated field starts at it â€” the owner's
// decision that a consumer with no ancestor provider falls back to the default. A record emits as
// designated aggregate initialization (`Theme{.accent = "blue"}`), a literal as `{value}`.
bool context_initial_value(const ir::Environment& env, std::span<const ir::RecordType> records,
                           std::string& out, std::string& error) {
    if (env_has_context_handlers(env, records)) {
        const std::optional<ContextHandlerInfo> info = context_handler_info_for_env(env, records);
        if (!info) {
            error = "the context `" + env.name + "` has no resolvable handler carrier";
            return false;
        }
        if (info->direct || env.argument.kind != ir::ExprKind::Record) {
            out = "{}";
            return true;
        }
        const ir::RecordType* record = nullptr;
        for (const ir::RecordType& candidate : records) {
            if (candidate.name == info->data_record) {
                record = &candidate;
                break;
            }
        }
        if (record == nullptr) {
            out = "{}";
            return true;
        }
        const ir::Component empty;
        std::string initializer;
        for (const ir::RecordMember& member : record->members) {
            if (ir::is_handler_type(member.type)) {
                continue;
            }
            const ir::RecordField* field = nullptr;
            for (const ir::RecordField& candidate : env.argument.fields) {
                if (candidate.name == member.name) {
                    field = &candidate;
                    break;
                }
            }
            if (field == nullptr || !field->value) {
                continue;
            }
            const ExprEmission value = emit_initializer_expr(*field->value, empty, records);
            if (!value.error.empty()) {
                error = "the default of context `" + env.name + "`: " + value.error;
                return false;
            }
            initializer += std::string(initializer.empty() ? "" : ", ") + "." + member.name +
                           " = " + value.text;
        }
        out = info->carrier_type + "{" + initializer + "}";
        return true;
    }
    if (env.argument.kind == ir::ExprKind::Literal) {
        if (const auto* text = std::get_if<std::string>(&env.argument.literal)) {
            out = "\"" + *text + "\"";
            return true;
        }
        if (const auto* boolean = std::get_if<bool>(&env.argument.literal)) {
            out = *boolean ? "true" : "false";
            return true;
        }
        if (const auto* number = std::get_if<double>(&env.argument.literal)) {
            // The shortest round-trip C++ form, the same rule the expression emitter uses for a
            // float literal.
            char buffer[64];
            const std::to_chars_result result =
                std::to_chars(buffer, buffer + sizeof buffer, *number);
            out = std::string(buffer, result.ptr);
            if (out.find_first_of(".eE") == std::string::npos) {
                out += ".0";
            }
            return true;
        }
        out = "{}";
        return true;
    }
    // A record default: emitted with the same initializer emitter a prop default uses.
    if (env.argument.kind == ir::ExprKind::Record) {
        const ir::Component empty;
        const ExprEmission emission = emit_initializer_expr(env.argument, empty);
        if (!emission.error.empty()) {
            error = "the default of context `" + env.name + "`: " + emission.error;
            return false;
        }
        out = emission.text;
        return true;
    }
    error = "the default of context `" + env.name +
            "` is not a compile-time constant; V1 accepts a literal or an object literal";
    return false;
}

} // namespace

bool environment_initial_value(const ir::Environment& env, std::span<const ir::RecordType> records,
                               std::string& out, std::string& error) {
    if (env.provider.rfind("context:", 0) == 0) {
        return context_initial_value(env, records, out, error);
    }
    if (env.provider == "breakpoint") {
        // The narrow layout is the safe first frame: a component that branches on the class renders
        // its compact layout until the host pushes the real one, which is the same rule
        // `responsive::size_class_for` applies to an unmeasured width.
        out = "\"compact\"";
        return true;
    }
    if (env.provider == "theme") {
        // The engine always has a built-in theme with id `default` (jsx-subset-v1.md section 7.1),
        // so the field starts at a value the host would also report.
        out = "\"default\"";
        return true;
    }
    if (env.provider == "reduced_motion") {
        // Motion is not reduced until the host says so, like the default of `MediaContext`.
        out = "false";
        return true;
    }
    if (env.provider == "media_query") {
        // A query that has not been evaluated yet does not match, which is the same answer a
        // malformed query gives: a component renders its non-matching layout for the first frame
        // rather than claiming a match it has not checked.
        out = "false";
        return true;
    }
    if (env.provider == "id") {
        // `useId` (ADR-066 item 1): a stable id from the instance key and the call ordinal. The
        // generated base computes it in its constructor, because the instance key is set before
        // build() and the ordinal is the declaration order, so the value is fixed for the life of
        // the instance and identical across a re-render.
        out = "{}";
        return true;
    }
    out = "std::string{}";
    return true;
}

bool emit_environment_set(const ir::Action& action, const ir::Component& component,
                          const std::string& value, std::string& body, std::string& error) {
    // #1236: `setTheme(value)` on a writable environment hook sets nothing here. An environment
    // value is host-owned, so the handler asks the host through the attached `EnvironmentSet`,
    // which validates the value and pushes it back through the generated setter. No host attached
    // (a bare harness) makes it a no-op, like an unset service, never a dropped write to the
    // component's own copy.
    const ir::Environment* env = nullptr;
    for (const ir::Environment& candidate : component.environment) {
        if (candidate.id == action.target) {
            env = &candidate;
        }
    }
    if (env == nullptr) {
        error = "an environment set names `" + action.target + "`, which is not declared";
        return false;
    }
    body += "if (environment_ != nullptr) {\n";
    body += "environment_->request(" + escape_string(env->provider) + ", " + value + ");\n";
    body += "}\n";
    return true;
}

void emit_environment_declarations(CppWriter& writer, const ir::Component& component,
                                   const ir::IrModule& module) {
    if (!has_environment(component)) {
        return;
    }
    writer.line("// Environment values (useBreakpoint/useTheme/useMediaQuery/useReducedMotion): "
                "engine-owned, read");
    writer.line("// by this component. The host pushes a new value when the window or theme");
    writer.line("// changes; the field is private so only the generated setter can move it. A");
    writer.line("// `context:` provider's value (ADR-066 item 5, issue #802) is pushed by the");
    writer.line("// ancestor component that provides it, or starts at the context default.");
    for (const ir::Environment& env : component.environment) {
        std::string initial;
        std::string error;
        if (!environment_initial_value(env, module.types, initial, error)) {
            // A bad default is a compile error upstream; the declaration still has to exist, so
            // the field starts empty and the error surfaces where the initial value is demanded.
            writer.line(environment_cpp_type(env, module.types) + " " + member_name(env.id) +
                        "{};");
            continue;
        }
        writer.line(environment_cpp_type(env, module.types) + " " + member_name(env.id) + " = " +
                    initial + ";");
        if (env.provider == "media_query") {
            // The query is parsed once, not per frame: the matcher holds the parsed list and the
            // host only re-evaluates it against the new media context.
            writer.line("tessera::ui::responsive::MediaQueryMatcher " + member_name(env.id) +
                        "matcher_;");
        }
    }
    // #1236: a writable hook's setter (`setTheme`) asks the host through the attached set. The
    // pointer is stored by attach_environment and cleared by detach_environment; a handler treats a
    // null pointer as "no host attached" and does nothing, like an unset service.
    const bool writable = std::any_of(component.environment.begin(), component.environment.end(),
                                      [](const ir::Environment& env) { return env.writable; });
    if (writable) {
        writer.line("tessera::ui::responsive::EnvironmentSet* environment_ = nullptr;");
    }
    for (const ir::Environment& env : component.environment) {
        if (env.provider.rfind("context:", 0) == 0) {
            // ADR-066 item 5 (issue #802): the value is pushed by the providing ancestor through
            // this setter; no host registration and no string thunk exist for it.
            writer.line("void set_environment_" + env.name + "(" +
                        environment_cpp_type(env, module.types) + " value);");
            continue;
        }
        writer.line("void set_environment_" + env.name + "(" +
                    environment_cpp_type(env, module.types) + " value);");
        if (env.provider == "media_query") {
            // The host hands the window's media context; the component evaluates its own parsed
            // query against it, so the hook and the cascade share one evaluator (issue #631).
            writer.line("void set_environment_" + env.name +
                        "_context(const tessera::ui::style::MediaContext& context);");
            // The query is parsed once per component update, not per frame.
            writer.line("void parse_environment_" + env.name + "();");
            continue;
        }
        if (env.provider == "id") {
            // `useId` is not host-pushed: the value is derived from the instance identity, so it is
            // computed once in the constructor and never set from outside.
            continue;
        }
        // The `EnvironmentConsumer::Fn` thunk: a plain function pointer plus the component, so the
        // set needs no `std::function` and no RTTI (ADR-024).
        writer.line("static void set_environment_" + env.name +
                    "_thunk(void* context, std::string_view value);");
    }
    // The host-facing registration, mirroring `attach_scheduler`/`attach_layout_observers`: the
    // component joins the window's set at mount and leaves it at unmount, so a resize reaches it
    // without the host knowing what a component is.
    writer.line("void attach_environment(tessera::ui::responsive::EnvironmentSet& values);");
    writer.line("void detach_environment(tessera::ui::responsive::EnvironmentSet& values);");
}

bool emit_environment_definitions(CppWriter& writer, const ir::Component& component,
                                  const ir::IrModule& module, const DirtyPlan& dirty,
                                  std::string& error) {
    if (!has_environment(component)) {
        return true;
    }
    (void)module;
    // A media-query hook parses its query once, at build time, from the IR argument. A query built
    // from state re-parses when the component updates, which is why the parse lives in
    // `apply_state()` rather than in a constructor.
    for (const ir::Environment& env : component.environment) {
        if (env.provider != "media_query") {
            continue;
        }
        const ExprEmission query = emit_expr(env.argument, component);
        if (!query.error.empty()) {
            error = "media query `" + env.id + "`: " + query.error;
            return false;
        }
        writer.open("void " + component.name + "::parse_environment_" + env.name + "()");
        writer.line(member_name(env.id) + "matcher_.parse(" + query.text + ");");
        writer.close("");
        writer.line("");
    }
    for (const ir::Environment& env : component.environment) {
        if (env.provider == "media_query") {
            // A media query is not pushed as a value: the host hands the component the window's
            // media context and the component evaluates its own parsed query against it. That is
            // what keeps the hook and the cascade on one evaluator (issue #631): the same
            // `style::evaluate` the stylesheet calls.
            writer.open("void " + component.name + "::set_environment_" + env.name +
                        "_context(const tessera::ui::style::MediaContext& context)");
            writer.line("set_environment_" + env.name + "(" + member_name(env.id) +
                        "matcher_.matches(context));");
            writer.close("");
            writer.line("");
            continue;
        }
        if (env.provider == "id") {
            // `useId` (ADR-066 item 1): the value is derived from the instance identity, so it has
            // no setter body. The declaration exists so the header's surface is uniform; nothing
            // calls it, because the value never changes.
            writer.open("void " + component.name + "::set_environment_" + env.name +
                        "(std::string value)");
            writer.line(
                "(void)value; // `useId` is derived from the instance identity, not pushed");
            writer.close("");
            writer.line("");
            continue;
        }
        if (env.provider.rfind("context:", 0) == 0) {
            // ADR-066 item 5 (issue #802): a context value is pushed by the providing ancestor.
            // The gate is dropped for a record (no generated equality in this slice, ADR-051
            // section 5), kept for a primitive: the value is a pure function of the provider's
            // own state, so an unchanged re-push costs nothing.
            const bool record = env.argument.kind == ir::ExprKind::Record ||
                                env_has_context_handlers(env, module.types);
            writer.open("void " + component.name + "::set_environment_" + env.name + "(" +
                        environment_cpp_type(env, module.types) + " value)");
            if (!record) {
                writer.open("if (" + member_name(env.id) + " == value)");
                writer.line("return;");
                writer.close("");
            }
            writer.line(member_name(env.id) + " = std::move(value);");
            // A record cell has one bit per read leaf (`env::crumb.title`), a primitive one bit
            // for the cell; a value no binding reads has no bit, so everything is marked.
            bool marked = false;
            for (const std::string& cell : dirty.cells) {
                if (cell == env.id || cell.rfind(env.id + ".", 0) == 0) {
                    writer.line("dirty_.set(" + dirty_bit_name(cell) + ");");
                    marked = true;
                }
            }
            if (!marked) {
                writer.line("mark_all_dirty();");
            }
            // A provider may hand the value down during build(), before the scheduler is attached.
            writer.line("update_ticket_.schedule_or_hold();");
            writer.close("");
            writer.line("");
            continue;
        }
        writer.open("void " + component.name + "::set_environment_" + env.name + "(" +
                    environment_cpp_type(env, module.types) + " value)");
        // Equality-gated like a state setter (ADR-041 decision 6): a host that pushes the same
        // value on every resize costs nothing, and a component that reads the value is not
        // re-rendered.
        writer.open("if (" + member_name(env.id) + " == value)");
        writer.line("return;");
        writer.close("");
        writer.line(member_name(env.id) + " = std::move(value);");
        writer.line("dirty_.set(kBit_" + member_name(env.id) + ");");
        writer.line("schedule_update();");
        writer.close("");
        writer.line("");
    }
    // The bool setter a media-query hook shares with every other provider: equality-gated, so a
    // resize that does not cross the query costs nothing.
    for (const ir::Environment& env : component.environment) {
        if (env.provider != "media_query") {
            continue;
        }
        writer.open("void " + component.name + "::set_environment_" + env.name + "(bool value)");
        writer.open("if (" + member_name(env.id) + " == value)");
        writer.line("return;");
        writer.close("");
        writer.line(member_name(env.id) + " = value;");
        writer.line("dirty_.set(kBit_" + member_name(env.id) + ");");
        writer.line("schedule_update();");
        writer.close("");
        writer.line("");
    }
    // One consumer per value, each with its own thunk so the provider and the field are fixed at
    // compile time (no map lookup, no string compare on the frame path). A media-query hook has no
    // string push, so it registers no consumer: the host calls its context setter directly. A
    // `useId` value is derived from the instance identity, so it has no provider to join either.
    for (const ir::Environment& env : component.environment) {
        if (env.provider == "media_query" || env.provider == "id" ||
            env.provider.rfind("context:", 0) == 0) {
            continue;
        }
        writer.open("void " + component.name + "::set_environment_" + env.name +
                    "_thunk(void* context, std::string_view value)");
        // `useReducedMotion()` pushes the words `true`/`false` through the same string set, so
        // the consumer table has one shape; the thunk is where the bool is recovered.
        const std::string argument =
            env.provider == "reduced_motion" ? "value == \"true\"" : "std::string(value)";
        writer.line("static_cast<" + component.name + "*>(context)->set_environment_" + env.name +
                    "(" + argument + ");");
        writer.close("");
        writer.line("");
    }
    // A component with no push consumer leaves the set untouched: say so, or -Wunused-parameter
    // fails the generated file under -Werror.
    const bool has_consumer = std::any_of(
        component.environment.begin(), component.environment.end(), [](const ir::Environment& env) {
            return !(env.provider == "media_query" || env.provider == "id" ||
                     env.provider.rfind("context:", 0) == 0);
        });
    const std::string values_param = std::string(has_consumer ? "" : "[[maybe_unused]] ") +
                                     "tessera::ui::responsive::EnvironmentSet& values";
    // #1236: the definitions share the declarations' writable test, so a writable base stores and
    // clears the set pointer around mount.
    const bool writable = std::any_of(component.environment.begin(), component.environment.end(),
                                      [](const ir::Environment& env) { return env.writable; });
    writer.open("void " + component.name + "::attach_environment(" + values_param + ")");
    if (writable) {
        // The set outlives the component (it is the host's), and detach_environment clears this.
        writer.line("environment_ = &values;");
    }
    for (const ir::Environment& env : component.environment) {
        if (env.provider == "media_query" || env.provider == "id" ||
            env.provider.rfind("context:", 0) == 0) {
            continue;
        }
        writer.line("values.attach(tessera::ui::responsive::EnvironmentConsumer{\"" + env.provider +
                    "\", &" + component.name + "::set_environment_" + env.name + "_thunk, this});");
    }
    writer.close("");
    writer.line("");
    writer.open("void " + component.name + "::detach_environment(" + values_param + ")");
    if (writable) {
        writer.line("environment_ = nullptr;");
    }
    for (const ir::Environment& env : component.environment) {
        if (env.provider == "media_query" || env.provider == "id" ||
            env.provider.rfind("context:", 0) == 0) {
            continue;
        }
        writer.line("values.detach(tessera::ui::responsive::EnvironmentConsumer{\"" + env.provider +
                    "\", &" + component.name + "::set_environment_" + env.name + "_thunk, this});");
    }
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal
