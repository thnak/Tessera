// SPDX-License-Identifier: MIT

// List indexing (issue #1610, ADR-134): `list[i]`, `list[i].member`, `list[i]?.member` and
// `list[i] ?? fallback` lower to the total `listIndex` IR kind. The front end has no types, so the
// receiver's declared type (a prop, a state, or a filter/slice/sort of one) decides between a list
// read and the `Record<string, T>` map read of ADR-111 item 4, and it supplies the zero value an
// index outside the list reads when the source wrote no fallback.

#include "expression_lowering_internal.hpp"
#include "tessera/compiler/ir/component.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"
#include "tessera/compiler/ir/types.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kUnsupported = "TESSERA_IR_UNSUPPORTED";

std::optional<std::string_view> unwrap(std::string_view type, std::string_view wrapper) {
    if (type.size() <= wrapper.size() + 1 || type.substr(0, wrapper.size()) != wrapper ||
        type.back() != '>') {
        return std::nullopt;
    }
    return type.substr(wrapper.size(), type.size() - wrapper.size() - 1);
}

const ir::RecordType* find_record(const ExpressionLoweringContext& context, std::string_view name) {
    if (context.records == nullptr) {
        return nullptr;
    }
    for (const ir::RecordType& record : *context.records) {
        if (record.name == name) {
            return &record;
        }
    }
    return nullptr;
}

// The type of `path` (dotted members) read from a value of `type`; empty when a step is unknown.
std::string walk(const ExpressionLoweringContext& context, std::string type,
                 std::string_view path) {
    while (!path.empty() && !type.empty()) {
        const std::size_t dot = path.find('.');
        const std::string_view name = path.substr(0, dot);
        const std::string_view inner = unwrap(type, "optional<").value_or(type);
        const ir::RecordType* record = find_record(context, inner);
        std::string next;
        if (record != nullptr) {
            for (const ir::RecordMember& member : record->members) {
                if (member.name == name) {
                    next = member.type;
                }
            }
        }
        type = std::move(next);
        path = dot == std::string_view::npos ? std::string_view() : path.substr(dot + 1);
    }
    return type;
}

} // namespace

// The declared IR type of a lowered expression, as far as the lowering can tell without a type
// pass: a prop or state (and a member path into it), a list operation's list, an index read's
// element, or a literal. Empty when unknown (a loop local, a call).
std::string static_type(const ExpressionLoweringContext& context, const ir::Expr& expr) {
    switch (expr.kind) {
    case ir::ExprKind::Ref: {
        const std::size_t dot = expr.id.find('.');
        const std::string base = expr.id.substr(0, dot);
        std::string type;
        if (base.rfind("prop::", 0) == 0 && context.props != nullptr) {
            for (const ir::Prop& prop : *context.props) {
                if ("prop::" + prop.name == base) {
                    type = prop.type;
                }
            }
        } else if (base.rfind("state::", 0) == 0 && context.states != nullptr) {
            for (const ir::State& cell : *context.states) {
                if (cell.id == base) {
                    type = cell.type;
                }
            }
        }
        return dot == std::string::npos
                   ? type
                   : walk(context, type, std::string_view(expr.id).substr(dot + 1));
    }
    case ir::ExprKind::ListFilter:
    case ir::ExprKind::ListSlice:
    case ir::ExprKind::ListSort:
    case ir::ExprKind::ListConcat:
        return expr.operands.empty() || !expr.operands[0] ? std::string()
                                                          : static_type(context, *expr.operands[0]);
    case ir::ExprKind::ListMap: {
        // Issue #1533: a mapped list's type is a list of its element expression's type. The
        // element expression is typed with the item (and index) bound, which `static_type` alone
        // cannot name for a local, so an unknown item type stays unknown here.
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return {};
        }
        const std::string element = static_type(context, *expr.operands[1]);
        return element.empty() ? std::string() : "list<" + element + ">";
    }
    case ir::ExprKind::ListReduce:
        // Issue #1533: a fold's type is its fold expression's type (the accumulator's); the
        // initial value carries it when the fold's shape does not name one.
        if (expr.operands.size() == 3 && expr.operands[2]) {
            const std::string folded = static_type(context, *expr.operands[2]);
            if (!folded.empty()) {
                return folded;
            }
        }
        return expr.operands.size() > 1 && expr.operands[1]
                   ? static_type(context, *expr.operands[1])
                   : std::string();
    case ir::ExprKind::HandlerRef:
        return {};
    case ir::ExprKind::ListIndex: {
        const std::string list = expr.operands.empty() || !expr.operands[0]
                                     ? std::string()
                                     : static_type(context, *expr.operands[0]);
        const std::optional<std::string_view> element = unwrap(list, "list<");
        return element ? walk(context, std::string(*element), expr.id) : std::string();
    }
    case ir::ExprKind::Call:
        if (expr.id == "mapKeys") {
            return "list<string>";
        }
        if (expr.id == "mapValues" && expr.operands.size() == 1 && expr.operands[0]) {
            const std::string map = static_type(context, *expr.operands[0]);
            constexpr std::string_view kMap = "map<string,";
            if (map.size() > kMap.size() + 1 && map.substr(0, kMap.size()) == kMap &&
                map.back() == '>') {
                return "list<" + map.substr(kMap.size(), map.size() - kMap.size() - 1) + ">";
            }
            return {};
        }
        if (expr.id == "unique" && !expr.operands.empty() && expr.operands[0]) {
            return static_type(context, *expr.operands[0]);
        }
        return {};
    case ir::ExprKind::Literal:
        if (std::holds_alternative<std::string>(expr.literal)) {
            return "string";
        }
        if (std::holds_alternative<std::int64_t>(expr.literal)) {
            return "int";
        }
        if (std::holds_alternative<double>(expr.literal)) {
            return "float";
        }
        return std::holds_alternative<bool>(expr.literal) ? "bool" : "";
    case ir::ExprKind::Array: {
        // A literal list is typed by its first element (lowering keeps literal elements typed).
        if (expr.operands.empty() || !expr.operands[0]) {
            return {};
        }
        const std::string element = static_type(context, *expr.operands[0]);
        return element.empty() ? std::string() : "list<" + element + ">";
    }
    default:
        return {};
    }
}

namespace {

// The zero value of `type` (ADR-134): what an index outside the list reads. Null when the type has
// no zero value in the IR (an optional, a node ref, an unknown name).
ir::ExprPtr zero_value(const ExpressionLoweringContext& context, std::string_view type,
                       int depth = 0) {
    if (type == "string" || type == "color") {
        return ir::make_literal(std::string());
    }
    if (type == "int") {
        return ir::make_literal(std::int64_t{0});
    }
    if (ir::is_floating_type(type) || type == "length") {
        return ir::make_literal(0.0);
    }
    if (type == "bool") {
        return ir::make_literal(false);
    }
    if (unwrap(type, "list<")) {
        return ir::make_array({});
    }
    if (unwrap(type, "map<string,")) {
        return ir::make_call("mapOf", {});
    }
    const ir::RecordType* record = find_record(context, type);
    if (record == nullptr || depth > 16) {
        return nullptr;
    }
    std::vector<ir::RecordField> fields;
    for (const ir::RecordMember& member : record->members) {
        if (member.optional) {
            continue; // an omitted optional member is empty (ir-v1-expr.md section 4.3)
        }
        ir::ExprPtr value = zero_value(context, member.type, depth + 1);
        if (!value) {
            return nullptr;
        }
        fields.push_back(ir::RecordField{member.name, std::move(value)});
    }
    return ir::make_record(record->name, std::move(fields));
}

} // namespace

const jsx::Expr* index_read_base(const jsx::Expr& expr, std::string& path) {
    const jsx::Expr* at = &expr;
    std::vector<std::string_view> names;
    while ((at->kind == jsx::ExprKind::Member || at->kind == jsx::ExprKind::OptionalMember) &&
           at->text != "[]" && at->operands.size() == 1 && at->operands[0]) {
        names.push_back(at->text);
        at = at->operands[0].get();
    }
    if (at->kind != jsx::ExprKind::Member || at->text != "[]" || at->operands.size() != 2 ||
        !at->operands[0] || !at->operands[1]) {
        return nullptr;
    }
    path.clear();
    for (auto name = names.rbegin(); name != names.rend(); ++name) {
        if (!path.empty()) {
            path += '.';
        }
        path += *name;
    }
    return at;
}

ir::ExprPtr lower_index_read(LoweringState& state, const jsx::Expr& expr,
                             const jsx::Expr* fallback) {
    std::string path;
    const jsx::Expr* index_node = index_read_base(expr, path);
    if (index_node == nullptr) {
        fail(state, "TESSERA_IR_MALFORMED", "an index read has no list and index", expr.span);
        return nullptr;
    }
    const jsx::Expr& key_source = *index_node->operands[1];
    ir::ExprPtr list = lower_expr(state, *index_node->operands[0]);
    ir::ExprPtr key = list ? lower_expr(state, key_source) : nullptr;
    if (!key) {
        return nullptr;
    }
    const std::string list_type = static_type(state.context, *list);
    if (list_type == "list<element>") {
        fail(state, "TESSERA_IR_SLOT",
             "an element list is read by index only as a child, `{list[i]}` (ADR-131)", expr.span);
        return nullptr;
    }
    // ADR-140 section 3.3 (#1798): an index read on an unknown/dynamic receiver (a JSON array or
    // object from `JSON.parse` or a service) is `indexGet`, with the member path and `??` fallback
    // folded around it. A declared list or map keeps its existing lowering below.
    if (state.context.tier == jsx::Tier::Interpreted &&
        (list_type.empty() || list_type == "unknown")) {
        std::vector<ir::ExprPtr> first_args;
        first_args.push_back(std::move(list));
        first_args.push_back(std::move(key));
        ir::ExprPtr result = ir::make_call("indexGet", std::move(first_args));
        std::string_view rest = path;
        while (!rest.empty()) {
            const std::size_t dot = rest.find('.');
            const std::string_view segment = rest.substr(0, dot);
            std::vector<ir::ExprPtr> segment_args;
            segment_args.push_back(std::move(result));
            segment_args.push_back(ir::make_literal(std::string(segment)));
            result = ir::make_call("indexGet", std::move(segment_args));
            rest = dot == std::string_view::npos ? std::string_view() : rest.substr(dot + 1);
        }
        if (fallback != nullptr) {
            ir::ExprPtr fallback_value = lower_expr(state, *fallback);
            if (!fallback_value) {
                return nullptr;
            }
            return ir::make_coalesce(std::move(result), std::move(fallback_value));
        }
        return result;
    }
    const bool literal_index = key_source.kind == jsx::ExprKind::Number;
    const bool list_operation =
        list->kind == ir::ExprKind::ListFilter || list->kind == ir::ExprKind::ListSlice ||
        list->kind == ir::ExprKind::ListSort || list->kind == ir::ExprKind::ListConcat ||
        list->kind == ir::ExprKind::ListMap || list->kind == ir::ExprKind::Array;
    const bool is_list = unwrap(list_type, "list<").has_value();
    const bool is_map = unwrap(list_type, "map<string,").has_value();
    // ADR-111 item 4: `record[key]` over a map, and over an untyped receiver with no member path or
    // fallback (the map form came first, so an unknown base keeps it).
    if (is_map ||
        (!is_list && !literal_index && !list_operation && path.empty() && fallback == nullptr)) {
        if (literal_index) {
            fail(state, kUnsupported,
                 "a map is read by a string key, not a number (ADR-111 item 4)", expr.span,
                 "write `m[\"key\"]` or `m[k]` with a string `k`");
            return nullptr;
        }
        if (!path.empty() || fallback != nullptr) {
            fail(state, kUnsupported,
                 "a map read has no member path or `??` fallback; it reads the zero value of an "
                 "absent key (ADR-111 item 4)",
                 expr.span, "test `m.has(k)` first");
            return nullptr;
        }
        std::vector<ir::ExprPtr> args;
        args.push_back(std::move(list));
        args.push_back(std::move(key));
        return ir::make_call("mapGet", std::move(args));
    }
    ir::ExprPtr zero;
    if (fallback != nullptr) {
        zero = lower_expr(state, *fallback);
        if (!zero) {
            return nullptr;
        }
    } else {
        const std::optional<std::string_view> element = unwrap(list_type, "list<");
        const std::string result_type =
            element ? walk(state.context, std::string(*element), path) : std::string();
        zero = result_type.empty() ? nullptr : zero_value(state.context, result_type);
        if (!zero) {
            fail(state, kUnsupported,
                 "the element type of this list is not known here, so an index outside it has no "
                 "zero value (ADR-134)",
                 expr.span, "write `list[i] ?? <default>`");
            return nullptr;
        }
    }
    return ir::make_list_index(std::move(list), std::move(key), std::move(zero), std::move(path));
}

} // namespace tessera::compiler::lowering::internal
