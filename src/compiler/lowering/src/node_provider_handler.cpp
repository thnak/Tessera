// SPDX-License-Identifier: MIT

// Issue #1612: lowering the `value` of a provider for a direct handler-valued static context.
// Split from node_lowering.cpp at the source-size limit.

#include "node_lowering_internal.hpp"
#include "record_internal.hpp"
#include "tessera/compiler/ir/handler_type.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::lowering::internal {

bool lower_provider_handler_value(NodeState& state, const rules::ContextInfo& declared,
                                  const jsx::Expr& value, jsx::Span span, ir::Node& node) {
    // Issue #1612: a handler-valued context takes a declared handler identifier (or null).
    if (value.kind == jsx::ExprKind::Null) {
        node.provider_value = ir::make_literal(ir::Null{});
        return true;
    }
    if (value.kind != jsx::ExprKind::Identifier) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "the `value` of a handler context names a declared handler or is null", span);
        return false;
    }
    const std::optional<HandlerShape> shape = state.hooks.handler_shape_by_name(value.text);
    if (!shape) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + value.text + "` is not a declared handler of this component", span,
                  "declare it as `const " + value.text + " = (...) => ...`");
        return false;
    }
    const std::optional<ir::HandlerTypeInfo> parsed = ir::parse_handler_type(declared.ir_type);
    bool matches = parsed && shape->returns_void && !shape->async &&
                   shape->params.size() == parsed->params.size();
    for (std::size_t i = 0; matches && i < parsed->params.size(); ++i) {
        matches = shape->params[i].type == parsed->params[i];
    }
    if (!matches) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "handler `" + value.text + "` does not have the signature `" + declared.ir_type +
                      "` of context `" + declared.name + "`",
                  span);
        return false;
    }
    node.provider_value = ir::make_handler_ref(shape->id, declared.ir_type);
    return true;
}

bool lower_provider_record_value(NodeState& state, const ir::RecordType& record,
                                 const jsx::Expr& value, std::string_view tag, jsx::Span span,
                                 ir::Node& node) {
    if (value.kind != jsx::ExprKind::Object) {
        fail_node(state, "TESSERA_IR_RECORD_VALUE",
                  "the `value` of a `<" + std::string(tag) + ">` provider is type `" + record.name +
                      "`, so it must be an object literal",
                  span);
        return false;
    }
    // The names resolver turns a shorthand field (`{ accent }`) into the dotted IR id it reads
    // (`prop::accent`), exactly as a record-typed prop default does.
    RecordLoweringState record_state{state.context.source_map,
                                     state.context.file,
                                     std::nullopt,
                                     &state.names,
                                     nullptr,
                                     &state.hooks};
    ir::ExprPtr lowered = lower_record_value(record_state, value, record, *state.context.records);
    if (!lowered) {
        if (!state.error && record_state.error) {
            state.error = std::move(record_state.error);
        }
        if (!state.error) {
            fail_node(state, "TESSERA_IR_RECORD_VALUE",
                      "the `value` of a `<" + std::string(tag) + ">` provider does not lower",
                      span);
        }
        return false;
    }
    node.provider_value = std::move(lowered);
    return true;
}
} // namespace tessera::compiler::lowering::internal
