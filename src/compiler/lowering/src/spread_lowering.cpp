// SPDX-License-Identifier: MIT

// Issue #1884: object spread in JSX attributes. The parser admits the props parameter, an object
// literal and identifier/member references; this pass resolves a reference to a declared record
// type through the props table, the loop-local types and the module record table, then yields the
// member list to the component or intrinsic attribute lowering.

#include "expression_lowering_internal.hpp"
#include "node_lowering_internal.hpp"
#include "record_internal.hpp"
#include "spread_lowering.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

std::string unwrap_optional(std::string type) {
    constexpr std::string_view kOptional = "optional<";
    if (type.size() > kOptional.size() + 1 && type.rfind(kOptional, 0) == 0 && type.back() == '>') {
        return type.substr(kOptional.size(), type.size() - kOptional.size() - 1);
    }
    return type;
}

// The type after reading `path` (dotted fields) from a value of `type`, or empty when a step is
// unknown. The record table must exist: without it no field type can be named.
std::string walk_fields(const NodeState& state, std::string type, std::string_view path) {
    if (state.context.records == nullptr) {
        return {};
    }
    while (!path.empty()) {
        if (path.front() == '.') {
            path.remove_prefix(1);
        }
        if (path.empty()) {
            break;
        }
        const std::size_t dot = path.find('.');
        const std::string_view name = path.substr(0, dot);
        // Named, so the view `record_name_of` returns into it stays valid.
        const std::string unwrapped = unwrap_optional(std::move(type));
        const std::optional<std::string_view> record_name =
            record_name_of(*state.context.records, unwrapped);
        const ir::RecordType* record =
            record_name ? find_record(*state.context.records, *record_name) : nullptr;
        if (record == nullptr) {
            return {};
        }
        bool found = false;
        for (const ir::RecordMember& member : record->members) {
            if (member.name == name) {
                type = member.type;
                found = true;
                break;
            }
        }
        if (!found) {
            return {};
        }
        path = dot == std::string_view::npos ? std::string_view() : path.substr(dot);
    }
    return type;
}

jsx::Expr make_reference(std::string text, jsx::Span span) {
    jsx::Expr expr;
    expr.kind = jsx::ExprKind::Identifier;
    expr.span = span;
    expr.height = 1;
    expr.text = std::move(text);
    return expr;
}

} // namespace

std::optional<std::string> declared_reference_type(const NodeState& state, std::string_view chain) {
    const NameResolver* names = &state.names;
    if (names == nullptr || chain.empty()) {
        return std::nullopt;
    }
    // The longest prefix that names a declared value, so `props.row.info` resolves `props.row`
    // first and then walks `info` through the record table.
    std::size_t end = chain.size();
    while (end != 0) {
        if (std::optional<std::string> base = names->declared_type(chain.substr(0, end)); base) {
            std::string resolved = walk_fields(state, *base, chain.substr(end));
            if (!resolved.empty()) {
                return resolved;
            }
        }
        const std::size_t dot = chain.rfind('.', end - 1);
        if (dot == std::string_view::npos) {
            break;
        }
        end = dot;
    }
    return std::nullopt;
}

bool expand_spread_fields(NodeState& state, const jsx::JsxAttribute& attribute,
                          const SpreadFieldConsumer& consume) {
    if (!attribute.expr) {
        fail_node(state, "TESSERA_IR_MALFORMED", "a spread attribute has no expression",
                  attribute.span);
        return false;
    }
    const jsx::Expr& source = *attribute.expr;
    if (source.kind == jsx::ExprKind::Object) {
        for (const jsx::ObjectProperty& property : source.properties) {
            if (!property.value) {
                fail_node(state, "TESSERA_IR_MALFORMED", "a spread property has no value",
                          property.key_span);
                return false;
            }
            if (!consume(property.key, *property.value, property.key_span)) {
                return false;
            }
        }
        return true;
    }
    if (source.kind != jsx::ExprKind::Identifier && source.kind != jsx::ExprKind::Member) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "a spread attribute needs an object literal, the props parameter, or a record "
                  "reference",
                  attribute.span,
                  "spread `props`, an object literal, or a value of a declared "
                  "record type");
        return false;
    }
    // A non-destructured props parameter spreads its declared props; the fields are read as
    // `props.<name>`, which the name resolver turns into the prop reference.
    const std::string& props_name = state.context.component.props_name;
    if (source.kind == jsx::ExprKind::Identifier && !props_name.empty() &&
        source.text == props_name) {
        if (state.context.declared_props == nullptr) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "a spread of the props parameter needs the component's declared props type",
                      attribute.span);
            return false;
        }
        for (const ir::Prop& prop : *state.context.declared_props) {
            jsx::Expr field = make_reference(props_name + "." + prop.name, attribute.span);
            if (!consume(prop.name, field, attribute.span)) {
                return false;
            }
        }
        return true;
    }
    const std::string chain = reference_chain(source);
    if (chain.empty()) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "a spread source must be a plain reference or member chain", attribute.span);
        return false;
    }
    std::optional<std::string> type = declared_reference_type(state, chain);
    if (!type) {
        ir::ExprPtr lowered = lower_node_expression(state, source);
        if (!lowered) {
            return false;
        }
        std::string inferred = static_type(node_expression_context(state), *lowered);
        if (!inferred.empty()) {
            type = std::move(inferred);
        }
    }
    if (!type) {
        fail_node(state, "TESSERA_IR_RECORD_VALUE",
                  "spread of `" + chain +
                      "` needs a declared record type, and the type is unknown here",
                  attribute.span,
                  "declare the value with a `type X = { ... }` alias or spread an object literal");
        return false;
    }
    if (state.context.records == nullptr) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "spread of `" + chain + "` needs the module record type table", attribute.span,
                  "spread an object literal");
        return false;
    }
    const std::optional<std::string_view> record_name =
        record_name_of(*state.context.records, *type);
    const ir::RecordType* record =
        record_name ? find_record(*state.context.records, *record_name) : nullptr;
    if (record == nullptr) {
        fail_node(state, "TESSERA_IR_RECORD_VALUE",
                  "spread of `" + chain + "` needs a record type; `" + *type +
                      "` is not a declared record",
                  attribute.span,
                  "spread a value of a `type X = { ... }` alias, or write the attributes out");
        return false;
    }
    for (const ir::RecordMember& member : record->members) {
        jsx::Expr field = make_reference(chain + "." + member.name, attribute.span);
        if (!consume(member.name, field, attribute.span)) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::compiler::lowering::internal
