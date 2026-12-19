// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Issue #1612: static contexts that carry a declared handler (directly or as a record member).
// The generated base passes a small carrier value: data fields plus, for each handler, the
// providing component's `void*` and a static thunk into its generated base. No `std::function` or
// closure is created for the handler; the thunk is resolved at compile time.
namespace tessera::compiler::codegen::internal {

struct ContextHandlerField {
    std::string name; // record member name; empty for a direct handler context
    std::string handler_type;
};

struct ContextHandlerInfo {
    std::string context;
    std::string carrier_type; // e.g. `Context_NavContext`
    std::string data_record;  // empty for a direct handler context
    bool direct = false;
    std::vector<ContextHandlerField> fields;
};

[[nodiscard]] bool context_type_has_handlers(std::string_view type,
                                             std::span<const ir::RecordType> records);
[[nodiscard]] bool env_has_context_handlers(const ir::Environment& env,
                                            std::span<const ir::RecordType> records);
[[nodiscard]] bool module_has_context_handlers(const ir::IrModule& module);
[[nodiscard]] std::string context_carrier_name(std::string_view context);
[[nodiscard]] const ContextHandlerInfo*
find_context_handler_info(const std::vector<ContextHandlerInfo>& infos, std::string_view context);
[[nodiscard]] std::optional<ContextHandlerInfo>
context_handler_info_for_env(const ir::Environment& env, std::span<const ir::RecordType> records);
[[nodiscard]] std::vector<ContextHandlerInfo>
module_context_handler_infos(const ir::IrModule& module);

// The generated C++ function-pointer type and parameter spellings of one handler value, e.g.
// `void (*)(void*, const std::string&)`.
struct HandlerThunkSignature {
    std::string pointer_type;
    std::string params_decl; // `void* context` or `void* context, const std::string& arg0`
    std::string call_args;   // `arg0, ...` (empty for a parameterless handler)
    bool has_params = false;
};

[[nodiscard]] std::optional<HandlerThunkSignature>
handler_thunk_signature(std::string_view handler_type);

[[nodiscard]] std::string context_handler_owner_member(std::string_view field);
[[nodiscard]] std::string context_handler_thunk_member(std::string_view field);
[[nodiscard]] std::string context_provider_thunk_name(std::string_view node_id,
                                                      std::string_view field);

// Emits the carrier structs after the module's record structs in `<module>_types.hpp`.
[[nodiscard]] bool emit_context_handler_carriers(CppWriter& writer, const ir::IrModule& module,
                                                 std::string& error);

// Emits the static provider thunks in the component's detail namespace, before build().
[[nodiscard]] bool emit_context_provider_thunks(CppWriter& writer, const ir::Component& component,
                                                const ir::IrModule& module,
                                                const std::vector<const ir::Binding*>& bindings,
                                                std::string& error);

// Emits the carrier value construction for `provider_node` into `variable`.
[[nodiscard]] bool emit_context_carrier_value(CppWriter& writer, const ir::Component& owner,
                                              const ir::IrModule& module,
                                              const ContextHandlerInfo& info,
                                              const ir::Node& provider_node,
                                              const std::string& variable, std::string& error);

// Emits a `callContext` action calling through the carrier's thunk.
[[nodiscard]] bool emit_call_context(const ir::Action& action, const ir::Component& component,
                                     std::span<const ir::Param> params,
                                     std::span<const ir::RecordType> records, std::string& body,
                                     std::string& error);

} // namespace tessera::compiler::codegen::internal
