// SPDX-License-Identifier: MIT

#include "emit_mutations.hpp"
#include "emit_payload_locals.hpp"
#include "events/emit_events.hpp"
#include "expr/emit_expr.hpp"

namespace tessera::compiler::codegen::internal {
namespace {

const ir::Mutation* find_mutation(const ir::Component& component, const std::string& id) {
    for (const ir::Mutation& mutation : component.mutations) {
        if (mutation.id == id) {
            return &mutation;
        }
    }
    return nullptr;
}

const ir::Service* find_service(const ir::Component& component, const std::string& id) {
    for (const ir::Service& service : component.services) {
        if (service.id == id) {
            return &service;
        }
    }
    return nullptr;
}

// A write to a state cell, marked dirty like any handler write (ADR-056).
std::string set_state(const std::string& id, const std::string& value) {
    return member_name(id) + " = " + value + ";\ndirty_.set(kBit_" + member_name(id) + ");\n";
}

std::string service_pointer(const ir::Service& service) {
    return "std::get<" + service.type + "*>(services_)";
}

} // namespace

bool uses_mutations(const ir::Component& component) {
    return !component.mutations.empty();
}

std::vector<std::string> mutation_headers(const ir::Component& component) {
    if (!uses_mutations(component)) {
        return {};
    }
    return {"tessera/ui/pending/mutation_cell.hpp", "tessera/ui/pending/resource_provider.hpp"};
}

std::string mutation_stem(const ir::Mutation& mutation) {
    return member_name(mutation.id);
}

void emit_mutation_fields(CppWriter& writer, const ir::Component& component) {
    for (const ir::Mutation& mutation : component.mutations) {
        writer.line("// `" + mutation.id + "`: guards double submit of `" + mutation.method +
                    "` (ADR-115).");
        writer.line("tessera::ui::pending::MutationCell " + mutation_stem(mutation) + ";");
    }
}

void emit_mutation_declarations(CppWriter& writer, const ir::Component& component) {
    for (const ir::Mutation& mutation : component.mutations) {
        writer.line("// Settles `" + mutation.id +
                    "`: clears pending, records the failure code, runs the declared handlers.");
        writer.line("void " + mutation_stem(mutation) +
                    "finish(bool mutation_ok, std::string_view mutation_error);");
    }
}

bool emit_mutation_sources(CppWriter& writer, const ir::Component& component, std::string& error) {
    for (const ir::Mutation& mutation : component.mutations) {
        const ir::Service* service = find_service(component, mutation.service);
        if (service == nullptr) {
            error = "TESSERA_CODEGEN_UNSUPPORTED: mutation `" + mutation.id +
                    "` names undeclared service `" + mutation.service + "`";
            return false;
        }
        writer.open("void " + component.name + "::" + mutation_stem(mutation) +
                    "finish(bool mutation_ok, std::string_view mutation_error)");
        const auto write_state = [&writer](const std::string& id, const std::string& value) {
            writer.line(member_name(id) + " = " + value + ";");
            writer.line("dirty_.set(kBit_" + member_name(id) + ");");
        };
        write_state(mutation.pending_state, "false");
        write_state(mutation.failed_state, "!mutation_ok");
        write_state(mutation.error_state,
                    "mutation_ok ? std::string() : std::string(mutation_error)");
        writer.line("if (mutation_ok) {");
        ++writer.indent;
        if (!mutation.on_success.empty()) {
            writer.line(method_name(mutation.on_success) + "(tessera::ui::Event{});");
        }
        for (const std::string& id : mutation.invalidates) {
            for (const ir::Resource& resource : component.resources) {
                if (resource.id != id) {
                    continue;
                }
                const ir::Service* read_service = find_service(component, resource.service);
                if (read_service == nullptr) {
                    error = "TESSERA_CODEGEN_UNSUPPORTED: resource `" + id +
                            "` names undeclared service `" + resource.service + "`";
                    return false;
                }
                writer.line("if (auto* const mutation_reads = " + service_pointer(*read_service) +
                            ") {");
                ++writer.indent;
                writer.line("tessera::ui::pending::provided_invalidate(*mutation_reads, \"" +
                            resource.method + "\");");
                --writer.indent;
                writer.line("}");
            }
        }
        --writer.indent;
        writer.line("} else {");
        ++writer.indent;
        if (!mutation.on_error.empty()) {
            writer.line(method_name(mutation.on_error) + "(tessera::ui::Event{});");
        }
        --writer.indent;
        writer.line("}");
        writer.line("schedule_update();");
        writer.close("");
        writer.line("");
    }
    return true;
}

bool emit_mutate_action(const ir::Action& action, const ir::Component& component,
                        std::span<const ir::Param> params, std::string& body, std::string& error) {
    const ir::Mutation* mutation = find_mutation(component, action.target);
    if (mutation == nullptr || action.args.size() != mutation->params.size()) {
        error = "a mutate action names `" + action.target +
                "`, which is not a mutation, or passes the wrong number of arguments";
        return false;
    }
    const ir::Service* service = find_service(component, mutation->service);
    if (service == nullptr) {
        error =
            "mutation `" + mutation->id + "` names undeclared service `" + mutation->service + "`";
        return false;
    }
    const std::string stem = mutation_stem(*mutation);
    body += "if (!" + stem + ".in_flight()) {\n";
    body += set_state(mutation->pending_state, "true");
    body += set_state(mutation->failed_state, "false");
    body += set_state(mutation->error_state, "std::string()");
    body += "tessera::ui::pending::ResourceKey mutation_args;\n";
    for (std::size_t index = 0; index < action.args.size(); ++index) {
        const ExprEmission argument =
            emit_expr(*action.args[index], component, payload_field_locals(params));
        if (!argument.error.empty()) {
            error = argument.error;
            return false;
        }
        body +=
            "mutation_args.field(\"" + mutation->params[index] + "\", " + argument.text + ");\n";
    }
    body += "if (mutation_args.overflow()) {\n" + stem +
            "finish(false, \"arguments_too_large\");\n} else if (auto* const mutation_service = " +
            service_pointer(*service) + ") {\n" + stem + ".start(*mutation_service, \"" +
            mutation->method +
            "\", mutation_args.view(), [this](bool mutation_ok, std::string_view "
            "mutation_error) {\n" +
            stem + "finish(mutation_ok, mutation_error);\n});\n} else {\n" + stem +
            "finish(false, \"service_unavailable\");\n}\n}\n";
    return true;
}

} // namespace tessera::compiler::codegen::internal
