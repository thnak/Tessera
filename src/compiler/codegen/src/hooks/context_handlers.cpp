// SPDX-License-Identifier: MIT

#include "context_handlers.hpp"
#include "core/emit_common.hpp"
#include "emit_payload_locals.hpp"
#include "events/emit_events.hpp"
#include "expr/emit_expr.hpp"
#include "tessera/compiler/ir/handler_type.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

std::string sanitize_identifier(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        const bool word =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        out += word ? c : '_';
    }
    return out;
}

std::string find_data_member_type(const ir::RecordMember& member,
                                  std::span<const ir::RecordType> records, std::string& error) {
    const std::optional<std::string> mapped = cpp_type(member.type, records);
    if (!mapped) {
        error = "TESSERA_CODEGEN_UNSUPPORTED: context record member `" + member.name +
                "` has no C++ type";
        return {};
    }
    return member.optional ? "std::optional<" + *mapped + ">" : *mapped;
}

void walk_provider_nodes(const ir::Node& node, const std::vector<ContextHandlerInfo>& infos,
                         std::vector<std::pair<const ir::Node*, const ContextHandlerInfo*>>& out) {
    if (!node.provider.empty()) {
        if (const ContextHandlerInfo* info = find_context_handler_info(infos, node.provider);
            info != nullptr) {
            out.emplace_back(&node, info);
        }
    }
    for (const ir::Node& child : node.children) {
        walk_provider_nodes(child, infos, out);
    }
    if (node.fallback) {
        walk_provider_nodes(*node.fallback, infos, out);
    }
    if (node.item_template) {
        walk_provider_nodes(*node.item_template, infos, out);
    }
}

} // namespace

bool context_type_has_handlers(std::string_view type, std::span<const ir::RecordType> records) {
    if (ir::is_handler_type(type)) {
        return true;
    }
    for (const ir::RecordType& record : records) {
        if (record.name == type) {
            return std::any_of(
                record.members.begin(), record.members.end(),
                [](const ir::RecordMember& member) { return ir::is_handler_type(member.type); });
        }
    }
    return false;
}

bool env_has_context_handlers(const ir::Environment& env, std::span<const ir::RecordType> records) {
    return env.provider.rfind("context:", 0) == 0 && context_type_has_handlers(env.type, records);
}

bool module_has_context_handlers(const ir::IrModule& module) {
    for (const ir::Component& component : module.components) {
        for (const ir::Environment& env : component.environment) {
            if (env_has_context_handlers(env, module.types)) {
                return true;
            }
        }
    }
    return false;
}

std::string context_carrier_name(std::string_view context) {
    return "Context_" + sanitize_identifier(context);
}

const ContextHandlerInfo* find_context_handler_info(const std::vector<ContextHandlerInfo>& infos,
                                                    std::string_view context) {
    for (const ContextHandlerInfo& info : infos) {
        if (info.context == context) {
            return &info;
        }
    }
    return nullptr;
}

std::optional<ContextHandlerInfo>
context_handler_info_for_env(const ir::Environment& env, std::span<const ir::RecordType> records) {
    if (!env_has_context_handlers(env, records)) {
        return std::nullopt;
    }
    ContextHandlerInfo info;
    info.context = env.provider.substr(8);
    info.carrier_type = context_carrier_name(info.context);
    if (ir::is_handler_type(env.type)) {
        info.direct = true;
        info.fields.push_back(ContextHandlerField{"", env.type});
        return info;
    }
    for (const ir::RecordType& record : records) {
        if (record.name != env.type) {
            continue;
        }
        info.data_record = record.name;
        for (const ir::RecordMember& member : record.members) {
            if (ir::is_handler_type(member.type)) {
                info.fields.push_back(ContextHandlerField{member.name, member.type});
            }
        }
        return info;
    }
    return std::nullopt;
}

std::vector<ContextHandlerInfo> module_context_handler_infos(const ir::IrModule& module) {
    std::map<std::string, const ir::Environment*> envs;
    for (const ir::Component& component : module.components) {
        for (const ir::Environment& env : component.environment) {
            if (env_has_context_handlers(env, module.types)) {
                envs.emplace(env.provider.substr(8), &env);
            }
        }
    }
    std::vector<ContextHandlerInfo> infos;
    infos.reserve(envs.size());
    for (const auto& [context, env] : envs) {
        if (std::optional<ContextHandlerInfo> info =
                context_handler_info_for_env(*env, module.types)) {
            infos.push_back(std::move(*info));
        }
    }
    return infos;
}

std::optional<HandlerThunkSignature> handler_thunk_signature(std::string_view handler_type) {
    const std::optional<ir::HandlerTypeInfo> parsed = ir::parse_handler_type(handler_type);
    if (!parsed) {
        return std::nullopt;
    }
    HandlerThunkSignature out;
    if (parsed->params.empty()) {
        out.pointer_type = "void (*)(void*)";
        out.params_decl = "void* context";
        return out;
    }
    std::vector<ir::Param> params;
    for (std::size_t i = 0; i < parsed->params.size(); ++i) {
        params.push_back(ir::Param{"arg" + std::to_string(i), parsed->params[i]});
    }
    const std::optional<PayloadParams> mapped = payload_params(params);
    if (!mapped) {
        return std::nullopt;
    }
    out.pointer_type = "void (*)(void*, " + mapped->types + ")";
    out.params_decl = "void* context, " + mapped->decl;
    out.call_args = mapped->args;
    out.has_params = true;
    return out;
}

std::string context_handler_owner_member(std::string_view field) {
    if (field.empty()) {
        return "context_handler_owner_";
    }
    return "context_handler_" + std::string(field) + "_owner_";
}

std::string context_handler_thunk_member(std::string_view field) {
    if (field.empty()) {
        return "context_handler_thunk_";
    }
    return "context_handler_" + std::string(field) + "_thunk_";
}

std::string thunk_member_declaration(const HandlerThunkSignature& sig, std::string_view name) {
    const std::string marker = "(*)";
    const std::size_t at = sig.pointer_type.find(marker);
    if (at == std::string::npos) {
        return sig.pointer_type + " " + std::string(name);
    }
    return sig.pointer_type.substr(0, at) + "(*" + std::string(name) + ")" +
           sig.pointer_type.substr(at + marker.size());
}

std::string context_provider_thunk_name(std::string_view node_id, std::string_view field) {
    return "context_handler_" + sanitize_identifier(node_id) + "_" +
           (field.empty() ? std::string("value") : std::string(field));
}

bool emit_context_handler_carriers(CppWriter& writer, const ir::IrModule& module,
                                   std::string& error) {
    const std::vector<ContextHandlerInfo> infos = module_context_handler_infos(module);
    for (const ContextHandlerInfo& info : infos) {
        writer.line("// Static context carrier `" + info.context + "` (issue #1612).");
        writer.open("struct " + info.carrier_type);
        if (info.direct) {
            const std::optional<HandlerThunkSignature> sig =
                handler_thunk_signature(info.fields.front().handler_type);
            if (!sig) {
                error = "TESSERA_CODEGEN_UNSUPPORTED: handler context `" + info.context +
                        "` has malformed handler type `" + info.fields.front().handler_type + "`";
                return false;
            }
            writer.line("void* " + context_handler_owner_member("") + " = nullptr;");
            writer.line(thunk_member_declaration(*sig, context_handler_thunk_member("")) +
                        " = nullptr;");
        } else {
            const ir::RecordType* record = find_record_type(module, info.data_record);
            if (record == nullptr) {
                error = "TESSERA_CODEGEN_UNSUPPORTED: context record `" + info.data_record +
                        "` is not in the type table";
                return false;
            }
            for (const ir::RecordMember& member : record->members) {
                if (ir::is_handler_type(member.type)) {
                    continue;
                }
                std::string type = find_data_member_type(member, module.types, error);
                if (!error.empty()) {
                    return false;
                }
                writer.line(type + " " + member.name + " = {};");
            }
            for (const ContextHandlerField& field : info.fields) {
                const std::optional<HandlerThunkSignature> sig =
                    handler_thunk_signature(field.handler_type);
                if (!sig) {
                    error = "TESSERA_CODEGEN_UNSUPPORTED: handler field `" + field.name +
                            "` of context `" + info.context + "` has malformed handler type `" +
                            field.handler_type + "`";
                    return false;
                }
                writer.line("void* " + context_handler_owner_member(field.name) + " = nullptr;");
                writer.line(
                    thunk_member_declaration(*sig, context_handler_thunk_member(field.name)) +
                    " = nullptr;");
            }
        }
        writer.close(";");
        writer.line("");
    }
    return true;
}

bool emit_context_provider_thunks(CppWriter& writer, const ir::Component& component,
                                  const ir::IrModule& module,
                                  const std::vector<const ir::Binding*>& bindings,
                                  std::string& error) {
    const std::vector<ContextHandlerInfo> infos = module_context_handler_infos(module);
    std::vector<std::pair<const ir::Node*, const ContextHandlerInfo*>> providers;
    walk_provider_nodes(component.root, infos, providers);
    const auto emit_one = [&](const ir::Node& node, const ContextHandlerInfo& info,
                              const ContextHandlerField& field, const ir::Expr& ref) -> bool {
        if (ref.kind != ir::ExprKind::HandlerRef) {
            return true;
        }
        const std::optional<HandlerThunkSignature> sig =
            handler_thunk_signature(field.handler_type);
        if (!sig) {
            error = "TESSERA_CODEGEN_UNSUPPORTED: handler context `" + info.context +
                    "` has a malformed handler type";
            return false;
        }
        const ir::Handler* handler = nullptr;
        const ir::Binding* binding = nullptr;
        if (ref.id.rfind("handler::", 0) == 0) {
            for (const ir::Handler& candidate : component.handlers) {
                if (candidate.id == ref.id) {
                    handler = &candidate;
                    break;
                }
            }
        } else if (ref.id.rfind("bind::", 0) == 0) {
            for (const ir::Binding* candidate : bindings) {
                if (candidate->id == ref.id) {
                    binding = candidate;
                    break;
                }
            }
        }
        if (handler == nullptr && binding == nullptr) {
            error = "TESSERA_CODEGEN_UNSUPPORTED: provider handler `" + ref.id +
                    "` is not declared by `" + component.name + "`";
            return false;
        }
        const std::vector<ir::Param>& target_params =
            handler != nullptr ? handler->params : binding->params;
        const std::optional<ir::HandlerTypeInfo> parsed =
            ir::parse_handler_type(field.handler_type);
        if (!parsed || parsed->params.size() != target_params.size()) {
            error = "TESSERA_CODEGEN_UNSUPPORTED: handler `" + ref.id +
                    "` does not match the context handler signature";
            return false;
        }
        for (std::size_t i = 0; i < parsed->params.size(); ++i) {
            if (target_params[i].type != parsed->params[i]) {
                error = "TESSERA_CODEGEN_UNSUPPORTED: handler `" + ref.id +
                        "` does not match the context handler signature";
                return false;
            }
        }
        const std::string method = handler != nullptr ? method_name(handler->id) : binding->region;
        const std::string name = context_provider_thunk_name(node.id, field.name);
        writer.open("void " + name + "(" + sig->params_decl + ")");
        writer.line("auto* component = static_cast<" + component.name + "*>(context);");
        if (sig->has_params) {
            writer.line("component->" + method + "(" + sig->call_args + ");");
        } else {
            writer.line("component->" + method + "(tessera::ui::Event{});");
        }
        writer.close("");
        writer.line("");
        return true;
    };
    for (const auto& [node, info] : providers) {
        if (node->provider_value == nullptr) {
            continue;
        }
        if (info->direct) {
            if (!emit_one(*node, *info, info->fields.front(), *node->provider_value)) {
                return false;
            }
            continue;
        }
        if (node->provider_value->kind != ir::ExprKind::Record) {
            continue;
        }
        for (const ir::RecordField& written : node->provider_value->fields) {
            if (!written.value || written.value->kind != ir::ExprKind::HandlerRef) {
                continue;
            }
            for (const ContextHandlerField& field : info->fields) {
                if (field.name == written.name) {
                    if (!emit_one(*node, *info, field, *written.value)) {
                        return false;
                    }
                    break;
                }
            }
        }
    }
    return true;
}

bool emit_context_carrier_value(CppWriter& writer, const ir::Component& owner,
                                const ir::IrModule& module, const ContextHandlerInfo& info,
                                const ir::Node& provider_node, const std::string& variable,
                                std::string& error) {
    if (provider_node.provider_value == nullptr) {
        return true;
    }
    writer.line(info.carrier_type + " " + variable + "{};");
    const auto emit_thunk = [&](const ContextHandlerField& field) {
        writer.line(variable + "." + context_handler_owner_member(field.name) + " = this;");
        writer.line(variable + "." + context_handler_thunk_member(field.name) + " = &" +
                    context_provider_thunk_name(provider_node.id, field.name) + ";");
    };
    if (info.direct) {
        if (provider_node.provider_value->kind == ir::ExprKind::HandlerRef) {
            emit_thunk(info.fields.front());
        }
        return true;
    }
    if (provider_node.provider_value->kind != ir::ExprKind::Record) {
        return true;
    }
    const ir::RecordType* record = find_record_type(module, info.data_record);
    if (record != nullptr) {
        for (const ir::RecordMember& member : record->members) {
            if (ir::is_handler_type(member.type)) {
                continue;
            }
            const ir::RecordField* written = nullptr;
            for (const ir::RecordField& field : provider_node.provider_value->fields) {
                if (field.name == member.name) {
                    written = &field;
                    break;
                }
            }
            if (written == nullptr || !written->value) {
                continue;
            }
            const ExprEmission value = emit_initializer_expr(*written->value, owner, module.types);
            if (!value.error.empty()) {
                error = "the value of context `" + info.context + "`: " + value.error;
                return false;
            }
            writer.line(variable + "." + member.name + " = " + value.text + ";");
        }
    }
    for (const ContextHandlerField& field : info.fields) {
        for (const ir::RecordField& written : provider_node.provider_value->fields) {
            if (field.name == written.name && written.value &&
                written.value->kind == ir::ExprKind::HandlerRef) {
                emit_thunk(field);
                break;
            }
        }
    }
    return true;
}

bool emit_call_context(const ir::Action& action, const ir::Component& component,
                       std::span<const ir::Param> params, std::span<const ir::RecordType> records,
                       std::string& body, std::string& error) {
    const std::size_t dot = action.target.find('.');
    const std::string env_id = action.target.substr(0, dot);
    const std::string field =
        dot == std::string::npos ? std::string() : action.target.substr(dot + 1);
    const ir::Environment* env = nullptr;
    for (const ir::Environment& candidate : component.environment) {
        if (candidate.id == env_id) {
            env = &candidate;
        }
    }
    if (env == nullptr) {
        error = "`" + action.target + "` is not an environment of `" + component.name + "`";
        return false;
    }
    if (field.empty() && !ir::is_handler_type(env->type)) {
        error = "`" + action.target + "` is not a handler-valued environment";
        return false;
    }
    if (!field.empty() && ir::is_handler_type(env->type)) {
        error = "`" + action.target + "` names a field of a direct handler context";
        return false;
    }
    const std::string base = member_name(env->id);
    const std::string owner_member = base + "." + context_handler_owner_member(field);
    const std::string thunk_member = base + "." + context_handler_thunk_member(field);
    std::string args;
    for (const ir::ExprPtr& arg : action.args) {
        if (!arg) {
            error = "a context handler argument is missing";
            return false;
        }
        const ExprEmission value =
            emit_expr(*arg, component, payload_field_locals(params), records);
        if (!value.error.empty()) {
            error = value.error;
            return false;
        }
        args += (args.empty() ? "" : ", ") + value.text;
    }
    body += "if (" + thunk_member + " != nullptr) {\n" + thunk_member + "(" + owner_member +
            (args.empty() ? "" : ", " + args) + ");\n}\n";
    return true;
}

} // namespace tessera::compiler::codegen::internal
