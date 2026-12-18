// SPDX-License-Identifier: MIT

// Expressions, actions, source spans and nodes to JSON.

#include "ir_json_internal.hpp"
#include "tessera/compiler/ir/ir_json.hpp"

#include <utility>

namespace tessera::compiler::ir {
namespace {

JsonValue literal_to_json(const LiteralValue& literal) {
    if (const auto* flag = std::get_if<bool>(&literal)) {
        return JsonValue::boolean(*flag);
    }
    if (const auto* integer = std::get_if<std::int64_t>(&literal)) {
        return JsonValue::integer(*integer);
    }
    if (const auto* number = std::get_if<double>(&literal)) {
        return JsonValue::number(*number);
    }
    if (const auto* text = std::get_if<std::string>(&literal)) {
        return JsonValue::string(*text);
    }
    return JsonValue{};
}

const Expr* operand(const Expr& expr, std::size_t index) {
    return index < expr.operands.size() ? expr.operands[index].get() : nullptr;
}

} // namespace

JsonValue expr_to_json(const Expr* expr) {
    if (expr == nullptr) {
        return JsonValue{};
    }
    JsonValue json = JsonValue::object();
    switch (expr->kind) {
    case ExprKind::Literal:
        json.set("kind", JsonValue::string("literal"));
        json.set("value", literal_to_json(expr->literal));
        break;
    case ExprKind::Ref:
        json.set("kind", JsonValue::string("ref"));
        json.set("id", JsonValue::string(expr->id));
        break;
    case ExprKind::Binary:
        json.set("kind", JsonValue::string("binary"));
        json.set("op", JsonValue::string(expr->op));
        json.set("left", expr_to_json(operand(*expr, 0)));
        json.set("right", expr_to_json(operand(*expr, 1)));
        break;
    case ExprKind::Unary:
        json.set("kind", JsonValue::string("unary"));
        json.set("op", JsonValue::string(expr->op));
        json.set("value", expr_to_json(operand(*expr, 0)));
        break;
    case ExprKind::Conditional:
        json.set("kind", JsonValue::string("conditional"));
        json.set("test", expr_to_json(operand(*expr, 0)));
        json.set("then", expr_to_json(operand(*expr, 1)));
        json.set("else", expr_to_json(operand(*expr, 2)));
        break;
    case ExprKind::Template: {
        json.set("kind", JsonValue::string("template"));
        JsonValue parts = JsonValue::array();
        for (const auto& part : expr->parts) {
            parts.push(part.expr ? expr_to_json(part.expr.get()) : JsonValue::string(part.text));
        }
        json.set("parts", std::move(parts));
        break;
    }
    case ExprKind::Call: {
        json.set("kind", JsonValue::string("call"));
        json.set("callee", JsonValue::string(expr->id));
        JsonValue args = JsonValue::array();
        for (const auto& arg : expr->operands) {
            args.push(expr_to_json(arg.get()));
        }
        json.set("args", std::move(args));
        break;
    }
    case ExprKind::Array: {
        json.set("kind", JsonValue::string("array"));
        JsonValue items = JsonValue::array();
        for (const auto& item : expr->operands) {
            items.push(expr_to_json(item.get()));
        }
        json.set("items", std::move(items));
        break;
    }
    case ExprKind::Record: {
        // Section 4.3: `fields` lists the written members in member order; an omitted optional
        // member is simply absent.
        json.set("kind", JsonValue::string("record"));
        json.set("type", JsonValue::string(expr->type));
        JsonValue fields = JsonValue::array();
        for (const auto& field : expr->fields) {
            JsonValue item = JsonValue::object();
            item.set("name", JsonValue::string(field.name));
            item.set("value", expr_to_json(field.value.get()));
            fields.push(std::move(item));
        }
        json.set("fields", std::move(fields));
        break;
    }
    case ExprKind::OptionalField:
        // ADR-066 item 1: `a?.b`. `field` is the member name, `value` the optional base.
        json.set("kind", JsonValue::string("optionalField"));
        json.set("field", JsonValue::string(expr->id));
        json.set("value", expr_to_json(operand(*expr, 0)));
        break;
    case ExprKind::Coalesce:
        // ADR-066 item 1: `a ?? b`. `value` is the optional, `fallback` the alternative.
        json.set("kind", JsonValue::string("coalesce"));
        json.set("value", expr_to_json(operand(*expr, 0)));
        json.set("fallback", expr_to_json(operand(*expr, 1)));
        break;
    case ExprKind::ListFilter:
        // ADR-066 item 3: `list.filter(item => <bool>)`. `item` is the name the predicate binds.
        json.set("kind", JsonValue::string("listFilter"));
        json.set("item", JsonValue::string(expr->id));
        json.set("list", expr_to_json(operand(*expr, 0)));
        json.set("predicate", expr_to_json(operand(*expr, 1)));
        break;
    case ExprKind::ListSlice: {
        // ADR-066 item 3: `list.slice(start, end)`. `bounds` is in source order, so one bound is
        // `slice(start)` and two are `slice(start, end)`.
        json.set("kind", JsonValue::string("listSlice"));
        json.set("list", expr_to_json(operand(*expr, 0)));
        JsonValue bounds = JsonValue::array();
        for (std::size_t i = 1; i < expr->operands.size(); ++i) {
            bounds.push(expr_to_json(operand(*expr, i)));
        }
        json.set("bounds", std::move(bounds));
        break;
    }
    case ExprKind::ListConcat: {
        // ADR-111 item 3: `[...a, x]`. `parts` are lists in source order; an element is written
        // as a one-element `array`.
        json.set("kind", JsonValue::string("listConcat"));
        JsonValue parts = JsonValue::array();
        for (std::size_t i = 0; i < expr->operands.size(); ++i) {
            parts.push(expr_to_json(operand(*expr, i)));
        }
        json.set("parts", std::move(parts));
        break;
    }
    case ExprKind::ListSort:
        // Issue #1625: `list.sort(...)`. `mode` is `default`, `key` or `less`; `item`/`other` are
        // the names the value expression binds, and `value` is the key or the less predicate.
        json.set("kind", JsonValue::string("listSort"));
        json.set("mode", JsonValue::string(expr->op));
        json.set("list", expr_to_json(operand(*expr, 0)));
        if (!expr->id.empty()) {
            json.set("item", JsonValue::string(expr->id));
        }
        if (!expr->id2.empty()) {
            json.set("other", JsonValue::string(expr->id2));
        }
        if (expr->operands.size() > 1) {
            json.set("value", expr_to_json(operand(*expr, 1)));
        }
        break;
    case ExprKind::ListMap:
        // Issue #1533: `list.map(item => <value>)`. `item` is the name the element expression
        // binds; `index` is written only when the arrow names one.
        json.set("kind", JsonValue::string("listMap"));
        json.set("item", JsonValue::string(expr->id));
        if (!expr->id2.empty()) {
            json.set("index", JsonValue::string(expr->id2));
        }
        json.set("list", expr_to_json(operand(*expr, 0)));
        json.set("value", expr_to_json(operand(*expr, 1)));
        break;
    case ExprKind::ListReduce:
        // Issue #1533: `list.reduce((acc, item) => <value>, init)`. `acc` and `item` are the
        // names the fold expression binds; `initial` is the initial value, `value` the fold.
        json.set("kind", JsonValue::string("listReduce"));
        json.set("acc", JsonValue::string(expr->id));
        json.set("item", JsonValue::string(expr->id2));
        json.set("list", expr_to_json(operand(*expr, 0)));
        json.set("initial", expr_to_json(operand(*expr, 1)));
        json.set("value", expr_to_json(operand(*expr, 2)));
        break;
    case ExprKind::HandlerRef:
        // Issue #1612: a declared handler carried by a static context provider.
        json.set("kind", JsonValue::string("handlerRef"));
        json.set("id", JsonValue::string(expr->id));
        if (!expr->type.empty()) {
            json.set("type", JsonValue::string(expr->type));
        }
        break;
    case ExprKind::ListFindIndex:
        // Issue #1884: `list.findIndex(item[, index] => <bool>)`. `item` is the predicate binding
        // and `index` is written only when the arrow names one.
        json.set("kind", JsonValue::string("listFindIndex"));
        json.set("item", JsonValue::string(expr->id));
        if (!expr->id2.empty()) {
            json.set("index", JsonValue::string(expr->id2));
        }
        json.set("list", expr_to_json(operand(*expr, 0)));
        json.set("predicate", expr_to_json(operand(*expr, 1)));
        break;
    case ExprKind::ListIndex:
        // Issue #1610 (ADR-134): `list[i]`. `field` is the optional member path read from the
        // element, `fallback` the value of an index outside the list.
        json.set("kind", JsonValue::string("listIndex"));
        json.set("list", expr_to_json(operand(*expr, 0)));
        json.set("index", expr_to_json(operand(*expr, 1)));
        if (!expr->id.empty()) {
            json.set("field", JsonValue::string(expr->id));
        }
        json.set("fallback", expr_to_json(operand(*expr, 2)));
        break;
    case ExprKind::Message: {
        // Issue #1046: `id` is the catalog message id, `args` the named placeholder values in
        // written order.
        json.set("kind", JsonValue::string("message"));
        json.set("id", JsonValue::string(expr->id));
        JsonValue args = JsonValue::array();
        for (const auto& field : expr->fields) {
            JsonValue item = JsonValue::object();
            item.set("name", JsonValue::string(field.name));
            item.set("value", expr_to_json(field.value.get()));
            args.push(std::move(item));
        }
        json.set("args", std::move(args));
        break;
    }
    case ExprKind::RecordUpdate: {
        // ADR-066 item 3: `{ ...record, field: value }`. `base` is the record's ref id and `fields`
        // the written members, in member order.
        json.set("kind", JsonValue::string("recordUpdate"));
        json.set("type", JsonValue::string(expr->type));
        json.set("base", JsonValue::string(expr->id));
        JsonValue fields = JsonValue::array();
        for (const auto& field : expr->fields) {
            JsonValue item = JsonValue::object();
            item.set("name", JsonValue::string(field.name));
            item.set("value", expr_to_json(field.value.get()));
            fields.push(std::move(item));
        }
        json.set("fields", std::move(fields));
        break;
    }
    case ExprKind::TypeGuard:
        // ADR-140 section 2 (#1796): a user type guard call.
        json.set("kind", JsonValue::string("typeGuard"));
        json.set("param", JsonValue::string(expr->id));
        json.set("value", expr_to_json(operand(*expr, 0)));
        json.set("predicate", expr_to_json(operand(*expr, 1)));
        break;
    case ExprKind::CheckCast:
        // ADR-140 section 2 (#1796): a checked cast to a declared type.
        json.set("kind", JsonValue::string("checkCast"));
        json.set("type", JsonValue::string(expr->type));
        json.set("value", expr_to_json(operand(*expr, 0)));
        break;
    case ExprKind::Lambda: {
        // ADR-140 section 3.1 (#1797): a function value.
        json.set("kind", JsonValue::string("lambda"));
        if (!expr->id.empty()) {
            json.set("name", JsonValue::string(expr->id));
        }
        JsonValue params = JsonValue::array();
        for (const std::string& param : expr->params) {
            params.push(JsonValue::string(param));
        }
        json.set("params", std::move(params));
        json.set("body", expr_to_json(operand(*expr, 0)));
        break;
    }
    case ExprKind::Invoke: {
        // ADR-140 section 3.1 (#1797): a function value call.
        json.set("kind", JsonValue::string("invoke"));
        json.set("callee", expr_to_json(operand(*expr, 0)));
        JsonValue args = JsonValue::array();
        for (std::size_t i = 1; i < expr->operands.size(); ++i) {
            args.push(expr_to_json(operand(*expr, i)));
        }
        json.set("args", std::move(args));
        break;
    }
    case ExprKind::ComponentRef:
        // ADR-140 section 3.2 (#1797): a component declaration used as a value.
        json.set("kind", JsonValue::string("componentRef"));
        json.set("id", JsonValue::string(expr->id));
        break;
    case ExprKind::Element:
        // ADR-140 section 3.1/3.2 (#1797): a JSX element as a value.
        json.set("kind", JsonValue::string("element"));
        json.set("element", expr->element ? to_json(*expr->element) : JsonValue{});
        break;
    }
    return json;
}

JsonValue value_to_json(const Expr* expr) {
    if (expr != nullptr && expr->kind == ExprKind::Literal) {
        return literal_to_json(expr->literal);
    }
    return expr_to_json(expr);
}

JsonValue to_json(const SourceSpan& span) {
    JsonValue json = JsonValue::object();
    json.set("file", JsonValue::string(span.file));
    json.set("offset", JsonValue::integer(span.offset));
    json.set("length", JsonValue::integer(span.length));
    json.set("line", JsonValue::integer(span.line));
    json.set("column", JsonValue::integer(span.column));
    json.set("endLine", JsonValue::integer(span.end_line));
    json.set("endColumn", JsonValue::integer(span.end_column));
    return json;
}

JsonValue params_to_json(const std::vector<Param>& params) {
    JsonValue list = JsonValue::array();
    for (const auto& param : params) {
        JsonValue json = JsonValue::object();
        json.set("name", JsonValue::string(param.name));
        json.set("type", JsonValue::string(param.type));
        list.push(std::move(json));
    }
    return list;
}

JsonValue to_json(const Node& node) {
    JsonValue json = JsonValue::object();
    json.set("kind", JsonValue::string(std::string(node_kind_name(node.kind))));
    json.set("id", JsonValue::string(node.id));
    json.set("uiId", JsonValue::string(node.ui_id));
    json.set("source", to_json(node.source));
    if (!node.automation_id.empty()) {
        json.set("automationId", JsonValue::string(node.automation_id));
    }
    if (!node.element.empty()) {
        json.set("element", JsonValue::string(node.element));
    }
    if (!node.component.empty()) {
        json.set("component", JsonValue::string(node.component));
    }
    if (node.component_expr) {
        json.set("componentExpr", expr_to_json(node.component_expr.get()));
    }
    if (node.dynamic_expr) {
        json.set("dynamic", expr_to_json(node.dynamic_expr.get()));
    }
    if (!node.spread_props.empty()) {
        JsonValue spreads = JsonValue::array();
        for (const ExprPtr& spread : node.spread_props) {
            spreads.push(expr_to_json(spread.get()));
        }
        json.set("spreadProps", std::move(spreads));
    }
    if (!node.mount.empty()) {
        json.set("mount", JsonValue::string(node.mount));
    }
    // ADR-131: named and indexed slots, omitted when empty (additive, irVersion 1).
    if (!node.name.empty()) {
        json.set("name", JsonValue::string(node.name));
    }
    if (!node.slot.empty()) {
        json.set("slot", JsonValue::string(node.slot));
    }
    if (node.slot_index) {
        json.set("index", expr_to_json(node.slot_index.get()));
    }
    if (node.lazy) {
        json.set("lazy", JsonValue::boolean(true));
    }
    if (node.key) {
        json.set("key", value_to_json(node.key.get()));
    }
    const auto write_map = [&](const char* name, const std::map<std::string, ExprPtr>& map) {
        if (map.empty()) {
            return;
        }
        JsonValue object = JsonValue::object();
        for (const auto& [key, value] : map) {
            object.set(key, value_to_json(value.get()));
        }
        json.set(name, std::move(object));
    };
    write_map("props", node.props);
    write_map("style", node.style);
    if (!node.events.empty()) {
        JsonValue events = JsonValue::object();
        for (const auto& [name, target] : node.events) {
            events.set(name, JsonValue::string(target));
        }
        json.set("events", std::move(events));
    }
    if (node.text) {
        json.set("text", expr_to_json(node.text.get()));
    }
    if (!node.provider.empty()) {
        // ADR-066 item 5 (issue #802): a `<Ctx.Provider>` node names the context and carries the
        // provider's value expression.
        json.set("provider", JsonValue::string(node.provider));
        if (node.provider_value) {
            json.set("providerValue", expr_to_json(node.provider_value.get()));
        }
    }
    if (!node.children.empty()) {
        JsonValue children = JsonValue::array();
        for (const auto& child : node.children) {
            children.push(to_json(child));
        }
        json.set("children", std::move(children));
    }
    if (node.condition) {
        json.set("condition", expr_to_json(node.condition.get()));
    }
    if (node.loop) {
        JsonValue loop = JsonValue::object();
        loop.set("kind", JsonValue::string("loop"));
        loop.set("item", JsonValue::string(node.loop->item));
        if (!node.loop->index.empty()) {
            loop.set("index", JsonValue::string(node.loop->index));
        }
        if (!node.loop->windowing.empty()) {
            loop.set("windowing", JsonValue::string(node.loop->windowing));
        }
        loop.set("source", expr_to_json(node.loop->source.get()));
        json.set("loop", std::move(loop));
    }
    if (node.presence) {
        // ADR-139: absent on every node not inside `AnimatePresence`, so a module without one
        // writes the bytes it wrote before. `wait` is written only when true (`mode="sync"` keeps
        // the documented `{layout, initial}` pair).
        JsonValue presence = JsonValue::object();
        presence.set("layout", JsonValue::string(
                                   node.presence->layout == PresenceLayout::Pop ? "pop" : "keep"));
        presence.set("initial", JsonValue::boolean(node.presence->initial));
        if (node.presence->wait) {
            presence.set("wait", JsonValue::boolean(true));
        }
        json.set("presence", std::move(presence));
    }
    if (node.fallback) {
        json.set("fallback", to_json(*node.fallback));
    }
    if (node.item_template) {
        json.set("itemTemplate", to_json(*node.item_template));
    }
    if (!node.image_sources.empty()) {
        // ADR-092 (#1299): a structured responsive source list, omitted when empty so a module
        // without `<picture>` writes the bytes it wrote before. Each group is one priority step;
        // its candidates are the files that compete by density within it.
        JsonValue groups = JsonValue::array();
        for (const ImageSourceGroup& group : node.image_sources) {
            JsonValue entry = JsonValue::object();
            if (!group.media.empty()) {
                entry.set("media", JsonValue::string(group.media));
            }
            if (!group.sizes.empty()) {
                entry.set("sizes", JsonValue::string(group.sizes));
            }
            if (!group.type.empty()) {
                entry.set("type", JsonValue::string(group.type));
            }
            JsonValue candidates = JsonValue::array();
            for (const ImageSourceFile& file : group.candidates) {
                JsonValue candidate = JsonValue::object();
                candidate.set("src", JsonValue::string(file.src));
                if (file.x > 0.0f) {
                    candidate.set("x", JsonValue::number(file.x));
                }
                if (file.w != 0) {
                    candidate.set("w", JsonValue::integer(file.w));
                }
                candidates.push(std::move(candidate));
            }
            entry.set("candidates", std::move(candidates));
            groups.push(std::move(entry));
        }
        json.set("sources", std::move(groups));
    }
    if (!node.media_sources.empty()) {
        // Issue #1793: the declared media source list of a Video/AudioPlayer node; emitted only
        // for those nodes, so a module without one writes the same bytes as before.
        JsonValue sources = JsonValue::array();
        for (const MediaSourceDecl& source : node.media_sources) {
            JsonValue entry = JsonValue::object();
            entry.set("src", JsonValue::string(source.src));
            if (!source.type.empty()) {
                entry.set("type", JsonValue::string(source.type));
            }
            sources.push(std::move(entry));
        }
        json.set("sources", std::move(sources));
    }
    return json;
}

} // namespace tessera::compiler::ir
