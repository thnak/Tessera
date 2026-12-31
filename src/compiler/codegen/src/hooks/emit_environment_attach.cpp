// SPDX-License-Identifier: MIT
//
// How a generated component joins the window's environment set: the consumers it registers, and the
// thunks the host's pushes arrive through.

#include "emit_environment.hpp"

#include <algorithm>
#include <string>

namespace tessera::compiler::codegen::internal {
namespace {

// The providers the host pushes: `useId` is derived from the instance identity and a `context:`
// value comes from an ancestor component.
bool host_pushed(const ir::Environment& env) {
    return env.provider != "id" && env.provider.rfind("context:", 0) != 0;
}

void emit_thunks(CppWriter& writer, const ir::Component& component) {
    for (const ir::Environment& env : component.environment) {
        if (!host_pushed(env)) {
            continue;
        }
        if (env.provider == "media_query") {
            writer.open("void " + component.name + "::set_environment_" + env.name +
                        "_media(void* context, const tessera::ui::style::MediaContext& media)");
            writer.line("auto* self = static_cast<" + component.name + "*>(context);");
            // Unchanged text parses nothing; a query built from state follows it here.
            writer.line("self->parse_environment_" + env.name + "();");
            writer.line("self->set_environment_" + env.name + "_context(media);");
            writer.close("");
            writer.line("");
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
}

void emit_consumers(CppWriter& writer, const ir::Component& component, const std::string& verb) {
    for (const ir::Environment& env : component.environment) {
        if (!host_pushed(env)) {
            continue;
        }
        if (env.provider == "media_query") {
            if (verb == "attach") {
                writer.line("values.attach(tessera::ui::responsive::EnvironmentMediaConsumer{&" +
                            component.name + "::set_environment_" + env.name + "_media, this});");
            }
            continue;
        }
        writer.line("values." + verb + "(tessera::ui::responsive::EnvironmentConsumer{\"" +
                    env.provider + "\", &" + component.name + "::set_environment_" + env.name +
                    "_thunk, this});");
    }
}

} // namespace

bool joins_environment(const ir::Component& component) {
    return std::any_of(component.environment.begin(), component.environment.end(), host_pushed);
}

void emit_environment_registration(CppWriter& writer, const ir::Component& component) {
    emit_thunks(writer, component);
    // A component with no push consumer leaves the set untouched: say so, or -Wunused-parameter
    // fails the generated file under -Werror.
    const std::string values_param =
        std::string(joins_environment(component) ? "" : "[[maybe_unused]] ") +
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
    emit_consumers(writer, component, "attach");
    writer.close("");
    writer.line("");
    writer.open("void " + component.name + "::detach_environment(" + values_param + ")");
    if (writable) {
        writer.line("environment_ = nullptr;");
    }
    emit_consumers(writer, component, "detach");
    if (std::any_of(component.environment.begin(), component.environment.end(),
                    [](const ir::Environment& env) { return env.provider == "media_query"; })) {
        writer.line("values.detach_all(this);");
    }
    writer.close("");
    writer.line("");
}

} // namespace tessera::compiler::codegen::internal
