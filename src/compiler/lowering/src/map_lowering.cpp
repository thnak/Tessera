// SPDX-License-Identifier: MIT

// `Record<string, T>` / `Map<string, T>` values (ADR-111 item 4): an object literal with computed
// keys, `new Map(...)`, `.get`/`.set`/`.delete`, `Object.keys` and `m[k]` lower to the pure
// `map*` calls of ir-v1-expr.md section 4.2. The front end has no types, so every form here is
// recognised by shape; the validator and codegen check the receiver's declared `map<string,V>`.

#include "expression_lowering_internal.hpp"
#include "hook_lowering_internal.hpp"
#include "tessera/compiler/ir/expr.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

bool is_call(const ir::Expr& expr, std::string_view id) {
    return expr.kind == ir::ExprKind::Call && expr.id == id;
}

// `mapSet(base, k, v)`. A base that is a literal map folds into it, so `new Map().set(k, v)` and
// `{ [k]: v }` are one `mapOf`, which needs no type to emit.
ir::ExprPtr map_set(ir::ExprPtr base, ir::ExprPtr key, ir::ExprPtr value) {
    if (is_call(*base, "mapOf")) {
        base->operands.push_back(std::move(key));
        base->operands.push_back(std::move(value));
        return base;
    }
    std::vector<ir::ExprPtr> args;
    args.push_back(std::move(base));
    args.push_back(std::move(key));
    args.push_back(std::move(value));
    return ir::make_call("mapSet", std::move(args));
}

ir::ExprPtr map_call(std::string id, ir::ExprPtr first, ir::ExprPtr second) {
    std::vector<ir::ExprPtr> args;
    args.push_back(std::move(first));
    if (second) {
        args.push_back(std::move(second));
    }
    return ir::make_call(std::move(id), std::move(args));
}

} // namespace

bool is_map_object(const jsx::Expr& object) {
    if (object.kind != jsx::ExprKind::Object) {
        return false;
    }
    if (object.properties.empty()) {
        return object.spread_base == nullptr;
    }
    return !object.computed_keys.empty();
}

ir::ExprPtr lower_map_object(LoweringState& state, const jsx::Expr& object) {
    // A map literal carries one leading spread base (or none); an interior or repeated spread has
    // no map form (ADR-140 section 3.3, #1798), so report it rather than dropping the later
    // sources.
    if (object.spread_base && (object.spread_base_position != 0 || !object.spread_parts.empty())) {
        fail(state, "TESSERA_IR_UNSUPPORTED", "a map literal takes exactly one leading spread",
             object.span);
        return nullptr;
    }
    ir::ExprPtr chain;
    if (object.spread_base) {
        chain = lower_expr(state, *object.spread_base);
        if (!chain) {
            return nullptr;
        }
    } else {
        chain = ir::make_call("mapOf", {});
    }
    for (std::size_t i = 0; i < object.properties.size(); ++i) {
        const jsx::ObjectProperty& property = object.properties[i];
        const jsx::Expr* key_expr =
            i < object.computed_keys.size() ? object.computed_keys[i].get() : nullptr;
        ir::ExprPtr key =
            key_expr != nullptr ? lower_expr(state, *key_expr) : ir::make_literal(property.key);
        ir::ExprPtr value = property.value ? lower_expr(state, *property.value) : nullptr;
        if (!key || !value) {
            if (!property.value) {
                fail(state, "TESSERA_IR_MALFORMED", "an object entry has no value", object.span);
            }
            return nullptr;
        }
        chain = map_set(std::move(chain), std::move(key), std::move(value));
    }
    return chain;
}

bool is_map_builder(const jsx::Expr& expr) {
    if (expr.kind != jsx::ExprKind::Call || expr.operands.empty() || !expr.operands[0]) {
        return false;
    }
    const jsx::Expr& callee = *expr.operands[0];
    if (expr.boolean) {
        return callee.kind == jsx::ExprKind::Identifier && callee.text == "Map";
    }
    return callee.kind == jsx::ExprKind::Member && callee.operands.size() == 1 &&
           callee.operands[0] && (callee.text == "set" || callee.text == "delete") &&
           is_map_builder(*callee.operands[0]);
}

ir::ExprPtr lower_map_builder(LoweringState& state, const jsx::Expr& call) {
    const jsx::Expr& callee = *call.operands[0];
    if (call.boolean) {
        // `new Map()` is empty; `new Map(m)` copies a map, and a map is a value, so it is `m`.
        if (call.operands.size() == 1) {
            return ir::make_call("mapOf", {});
        }
        return call.operands[1] ? lower_expr(state, *call.operands[1]) : nullptr;
    }
    ir::ExprPtr base = lower_expr(state, *callee.operands[0]);
    if (!base) {
        return nullptr;
    }
    const bool set = callee.text == "set";
    if (call.operands.size() != (set ? 3U : 2U) || !call.operands[1] ||
        (set && !call.operands[2])) {
        fail(state, "TESSERA_IR_MALFORMED",
             set ? "`.set` takes a key and a value" : "`.delete` takes a key", call.span);
        return nullptr;
    }
    ir::ExprPtr key = lower_expr(state, *call.operands[1]);
    if (!key) {
        return nullptr;
    }
    if (!set) {
        return map_call("mapDelete", std::move(base), std::move(key));
    }
    ir::ExprPtr value = lower_expr(state, *call.operands[2]);
    return value ? map_set(std::move(base), std::move(key), std::move(value)) : nullptr;
}

ir::ExprPtr lower_map_get(LoweringState& state, const jsx::Expr& call, const jsx::Expr& receiver) {
    ir::ExprPtr base = lower_expr(state, receiver);
    ir::ExprPtr key = base && call.operands.size() == 2 && call.operands[1]
                          ? lower_expr(state, *call.operands[1])
                          : nullptr;
    if (!key) {
        fail(state, "TESSERA_IR_MALFORMED", "`.get` takes one key", call.span);
        return nullptr;
    }
    return map_call("mapGet", std::move(base), std::move(key));
}

ir::ExprPtr lower_object_keys(LoweringState& state, const jsx::Expr& call) {
    ir::ExprPtr base = call.operands.size() == 2 && call.operands[1]
                           ? lower_expr(state, *call.operands[1])
                           : nullptr;
    if (!base) {
        fail(state, "TESSERA_IR_MALFORMED", "`Object.keys` takes one map", call.span);
        return nullptr;
    }
    // A list has no keys; also what `for (const [a, b] of list)` becomes.
    if (static_type(state.context, *base).starts_with("list<")) {
        fail(state, "TESSERA_IR_UNSUPPORTED",
             "a `[key, value]` entry and `Object.keys` take a map, and this value is a list",
             call.span, "name the item and read its fields");
        return nullptr;
    }
    return map_call("mapKeys", std::move(base), nullptr);
}

// Issue #1533: `Object.values(m)` is `mapValues(m)`, the values in insertion order.
ir::ExprPtr lower_object_values(LoweringState& state, const jsx::Expr& call) {
    ir::ExprPtr base = call.operands.size() == 2 && call.operands[1]
                           ? lower_expr(state, *call.operands[1])
                           : nullptr;
    if (!base) {
        fail(state, "TESSERA_IR_MALFORMED", "`Object.values` takes one map", call.span);
        return nullptr;
    }
    return map_call("mapValues", std::move(base), nullptr);
}

// Issue #1533 follow-up: a `for...of` or `.map` over a map-typed reference (`for (const k of m)`)
// walks its keys, so the loop source becomes `mapKeys(m)`. The front end has no type pass; the
// declared type of the reference decides, exactly as it does for `m[k]` and `m.has(k)`.
bool is_map_source_reference(const jsx::Expr& source, const NameResolver& names) {
    if (source.kind != jsx::ExprKind::Identifier && source.kind != jsx::ExprKind::Member) {
        return false;
    }
    const std::string chain = reference_chain(source);
    if (chain.empty()) {
        return false;
    }
    const std::optional<std::string> type = names.declared_type(chain);
    return type && type->rfind("map<string,", 0) == 0;
}

ir::ExprPtr wrap_map_loop_source(const jsx::Expr& source_expr, ir::ExprPtr source,
                                 const NameResolver& names) {
    if (!source) {
        return nullptr;
    }
    if (!is_map_source_reference(source_expr, names)) {
        return source;
    }
    std::vector<ir::ExprPtr> args;
    args.push_back(std::move(source));
    return ir::make_call("mapKeys", std::move(args));
}

// A map-typed `useState` initial: `{}`, `{ "a": 1 }` or `new Map()`, with literal-keyed entries
// allowed here because the declared type says it is a map.
ir::ExprPtr lower_map_initial(HookState& state, const jsx::Expr& object,
                              const NameResolver& names) {
    ir::ExprPtr literal = ir::make_call("mapOf", {});
    for (const jsx::ObjectProperty& property : object.properties) {
        if (!object.computed_keys.empty() || !property.value || object.spread_base) {
            internal::fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                                "a map initial lists literal keys: `{ \"a\": 1 }`", object.span);
            return nullptr;
        }
        ir::ExprPtr value = lower_component_expression(state, *property.value, names);
        if (!value) {
            return nullptr;
        }
        literal = map_set(std::move(literal), ir::make_literal(property.key), std::move(value));
    }
    return literal;
}

} // namespace tessera::compiler::lowering::internal
