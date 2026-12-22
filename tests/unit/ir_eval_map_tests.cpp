// SPDX-License-Identifier: MIT
//
// ADR-111 item 4 / issue #1533: `map<string,V>` values in the evaluator. The pure `map*` calls
// match the generated `tessera::ui::StringMap<V>` (insertion order, first position of a repeated
// key, last value, total reads), a map is copied rather than mutated, and `Object.keys`/a spread
// can feed a handler loop.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace eval = tessera::compiler::eval;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "ir_eval_map: " << message << "\n";
        ++failures;
    }
}

ir::ExprPtr lit(std::int64_t value) {
    return ir::make_literal(value);
}
ir::ExprPtr text(const std::string& value) {
    return ir::make_literal(value);
}
ir::ExprPtr ref(const std::string& name) {
    return ir::make_ref(name);
}
template<typename... Items> ir::ExprPtr call(const std::string& name, Items... items) {
    std::vector<ir::ExprPtr> args;
    (args.push_back(std::move(items)), ...);
    return ir::make_call(name, std::move(args));
}

eval::Value int_value(std::int32_t value) {
    return eval::Value::of_int(value);
}
eval::Value map_of(std::vector<std::pair<std::string, eval::Value>> entries,
                   std::optional<eval::Value> zero = std::nullopt) {
    eval::MapValue map;
    map.entries = std::move(entries);
    map.zero = std::move(zero);
    return eval::Value::of_map(std::move(map));
}

// `m = { a: 1, b: 2 }` as the state cell `state::m`.
eval::Scope base_scope() {
    eval::Scope scope;
    scope["state::m"] = map_of({{"a", int_value(1)}, {"b", int_value(2)}});
    scope["state::n"] = int_value(0);
    scope["state::rows"] = eval::Value::of_list({int_value(1), int_value(2)});
    return scope;
}

std::optional<eval::Value> eval_expr(const ir::Expr& expr, const eval::Scope& scope) {
    eval::Evaluator evaluator;
    const auto result = evaluator.evaluate(expr, scope);
    check(result.has_value(), "evaluates: " + (result ? std::string() : result.error().message));
    return result ? std::optional<eval::Value>(*result) : std::nullopt;
}

void test_literal_and_get() {
    const eval::Scope scope = base_scope();
    const auto map =
        eval_expr(*call("mapOf", text("a"), lit(1), text("b"), lit(2), text("a"), lit(9)), scope);
    check(map && map->as_map() != nullptr, "mapOf builds a map");
    if (map && map->as_map() != nullptr) {
        const eval::MapValue* held = map->as_map();
        check(held->entries.size() == 2, "a repeated key keeps one entry");
        check(held->entries[0].first == "a" && *held->entries[0].second.as_int() == 9,
              "the repeated key keeps its first position and its last value");
        check(held->entries[1].first == "b", "the later key appends in insertion order");
        check(held->zero && *held->zero->as_int() == 0, "the absent zero follows the element type");
    }
    const auto present = eval_expr(*call("mapGet", ref("state::m"), text("b")), scope);
    check(present && *present->as_int() == 2, "mapGet reads a present key");
    const auto absent = eval_expr(*call("mapGet", ref("state::m"), text("z")), scope);
    check(absent && absent->as_int() != nullptr && *absent->as_int() == 0,
          "mapGet of an absent key is the zero value, not an error");
    const auto has = eval_expr(*call("mapHas", ref("state::m"), text("a")), scope);
    check(has && has->as_bool() != nullptr && *has->as_bool(), "mapHas finds a key");
    const auto missing = eval_expr(*call("mapHas", ref("state::m"), text("z")), scope);
    check(missing && missing->as_bool() != nullptr && !*missing->as_bool(),
          "mapHas is false for an absent key");
    const auto includes = eval_expr(*call("includes", ref("state::m"), text("b")), scope);
    check(includes && includes->as_bool() != nullptr && *includes->as_bool(),
          "the shared `includes` walks a map receiver as membership (m.has(k))");
}

void test_copy_writes() {
    const eval::Scope scope = base_scope();
    const auto set = eval_expr(*call("mapSet", ref("state::m"), text("c"), lit(3)), scope);
    check(set && set->as_map() != nullptr && set->as_map()->entries.size() == 3,
          "mapSet appends a new key");
    check(scope.at("state::m").as_map()->entries.size() == 2,
          "mapSet returns a copy and leaves the scope's map alone");
    const auto replaced = eval_expr(*call("mapSet", ref("state::m"), text("a"), lit(7)), scope);
    check(replaced && replaced->as_map() != nullptr && replaced->as_map()->entries.size() == 2 &&
              replaced->as_map()->entries[0].first == "a" &&
              *replaced->as_map()->entries[0].second.as_int() == 7,
          "mapSet replaces an existing key in its first position");
    const auto removed = eval_expr(*call("mapDelete", ref("state::m"), text("a")), scope);
    check(removed && removed->as_map() != nullptr && removed->as_map()->entries.size() == 1 &&
              removed->as_map()->entries[0].first == "b",
          "mapDelete removes the key and keeps the order of the rest");
    const auto keys = eval_expr(*call("mapKeys", ref("state::m")), scope);
    check(keys && keys->as_list() != nullptr && keys->as_list()->size() == 2 &&
              *(*keys->as_list())[0].as_string() == "a" &&
              *(*keys->as_list())[1].as_string() == "b",
          "mapKeys lists the keys in insertion order");
}

void test_map_values() {
    // Issue #1533: `Object.values(m)` -> `mapValues(m)`, the values in insertion order.
    const eval::Scope scope = base_scope();
    const auto values = eval_expr(*call("mapValues", ref("state::m")), scope);
    check(values && values->as_list() != nullptr && values->as_list()->size() == 2 &&
              *(*values->as_list())[0].as_int() == 1 && *(*values->as_list())[1].as_int() == 2,
          "mapValues lists the values in insertion order");
    eval::Evaluator evaluator;
    const auto bad = evaluator.evaluate(*call("mapValues", lit(1)), scope);
    check(!bad.has_value() && bad.error().code == "TESSERA_IR_EVAL_TYPE",
          "mapValues of a non-map is a type error");
}

void test_equality_and_describe() {
    const eval::Value first = map_of({{"a", int_value(1)}, {"b", int_value(2)}});
    const eval::Value same = map_of({{"a", int_value(1)}, {"b", int_value(2)}});
    const eval::Value reordered = map_of({{"b", int_value(2)}, {"a", int_value(1)}});
    check(eval::identical(first, same), "the same entries in the same order are identical");
    check(!eval::identical(first, reordered), "the same entries in another order are not");
    check(eval::type_name(first) == "map", "the type name is map");
    check(eval::describe(first) == "{\"a\": 1, \"b\": 2}", "describe lists the entries");
}

void test_loop_sources() {
    eval::Evaluator evaluator;
    eval::Scope scope = base_scope();
    auto for_each = [](const std::string& item, ir::ExprPtr source, const std::string& target,
                       ir::ExprPtr value) {
        ir::Action loop;
        loop.kind = ir::ActionKind::ForEach;
        loop.item = item;
        loop.value = std::move(source);
        ir::Action body;
        body.kind = ir::ActionKind::Set;
        body.target = target;
        body.item = "sum"; // the updater's parameter
        body.value = std::move(value);
        loop.then_actions.push_back(std::move(body));
        return loop;
    };
    // `for (const k of Object.keys(m)) { setN((sum) => sum + length(k)) }`: two 1-character keys.
    std::vector<ir::Action> keys_loop;
    std::vector<ir::ExprPtr> key_length;
    key_length.push_back(ref("k"));
    keys_loop.push_back(
        for_each("k", call("mapKeys", ref("state::m")), "state::n",
                 ir::make_binary("+", ref("sum"), ir::make_call("length", std::move(key_length)))));
    const auto keys_ran = evaluator.run(keys_loop, scope);
    check(keys_ran.has_value(), "a loop over mapKeys runs");
    check(scope.at("state::n").as_int() != nullptr && *scope.at("state::n").as_int() == 2,
          "the map key loop ran for both keys");

    // `for (const it of [...rows, 5]) { setN((sum) => sum + it) }`: the spread is one listConcat
    // source.
    scope["state::n"] = int_value(0);
    std::vector<ir::Action> spread_loop;
    std::vector<ir::ExprPtr> parts;
    parts.push_back(ref("state::rows"));
    std::vector<ir::ExprPtr> tail;
    tail.push_back(lit(5));
    parts.push_back(ir::make_array(std::move(tail)));
    spread_loop.push_back(for_each("it", ir::make_list_concat(std::move(parts)), "state::n",
                                   ir::make_binary("+", ref("sum"), ref("it"))));
    const auto spread_ran = evaluator.run(spread_loop, scope);
    check(spread_ran.has_value(), "a loop over a listConcat runs");
    check(scope.at("state::n").as_int() != nullptr && *scope.at("state::n").as_int() == 8,
          "the spread loop visited the list and the appended element");
}

void test_empty_map_with_seeded_zero() {
    eval::Scope scope;
    scope["state::empty"] = map_of({}, int_value(0));
    const auto value = eval_expr(*call("mapGet", ref("state::empty"), text("x")), scope);
    check(value && value->as_int() != nullptr && *value->as_int() == 0,
          "an empty map with a seeded element zero reads zero for an absent key");
}

} // namespace

int main() {
    test_literal_and_get();
    test_copy_writes();
    test_map_values();
    test_equality_and_describe();
    test_loop_sources();
    test_empty_map_with_seeded_zero();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "ir eval map tests passed\n";
    return 0;
}
