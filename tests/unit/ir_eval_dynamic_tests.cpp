// SPDX-License-Identifier: MIT
//
// ADR-140 section 2 (#1796): the evaluator's dynamic value model: JSON/unknown trees, tuples,
// `typeof` / `in` / `Array.isArray` / user type guards, and checked casts that fail as a value.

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
        tessera::testing::err() << "ir_eval_dynamic: " << message << "\n";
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

eval::Value json_null() {
    eval::JsonValue value;
    value.kind = eval::JsonValue::Kind::Null;
    return eval::Value::of_json(std::move(value));
}
eval::Value json_bool(bool flag) {
    eval::JsonValue value;
    value.kind = eval::JsonValue::Kind::Bool;
    value.boolean = flag;
    return eval::Value::of_json(std::move(value));
}
eval::Value json_number(double number) {
    eval::JsonValue value;
    value.kind = eval::JsonValue::Kind::Number;
    value.number = number;
    return eval::Value::of_json(std::move(value));
}
eval::Value json_string(std::string text) {
    eval::JsonValue value;
    value.kind = eval::JsonValue::Kind::String;
    value.text = std::move(text);
    return eval::Value::of_json(std::move(value));
}
eval::Value json_array(std::vector<eval::Value> items) {
    eval::JsonValue value;
    value.kind = eval::JsonValue::Kind::Array;
    value.items = std::move(items);
    return eval::Value::of_json(std::move(value));
}
eval::Value json_object(std::vector<std::pair<std::string, eval::Value>> members) {
    eval::JsonValue value;
    value.kind = eval::JsonValue::Kind::Object;
    value.members = std::move(members);
    return eval::Value::of_json(std::move(value));
}

std::optional<eval::Value> eval_expr(const ir::Expr& expr, const eval::Scope& scope,
                                     const std::vector<ir::RecordType>* types = nullptr) {
    eval::Evaluator evaluator;
    evaluator.set_record_types(types);
    auto result = evaluator.evaluate(expr, scope);
    check(result.has_value(), "evaluates: " + (result ? std::string() : result.error().message));
    return result ? std::optional<eval::Value>(*result) : std::nullopt;
}

bool bool_of(const ir::Expr& expr, const eval::Scope& scope, bool expected,
             const std::string& what) {
    const auto result = eval_expr(expr, scope);
    const bool ok = result && result->as_bool() != nullptr && *result->as_bool() == expected;
    check(ok, what);
    return ok;
}

std::string string_of(const ir::Expr& expr, const eval::Scope& scope, const std::string& what) {
    const auto result = eval_expr(expr, scope);
    if (!result || result->as_string() == nullptr) {
        check(false, what + " (not a string)");
        return {};
    }
    return *result->as_string();
}

// `typeof` and `Array.isArray` over typed and JSON values.
void test_typeof_and_is_array() {
    eval::Scope scope;
    scope["state::int"] = eval::Value::of_int(4);
    scope["state::float"] = eval::Value::of_float(1.5);
    scope["state::bool"] = eval::Value::of_bool(true);
    scope["state::text"] = eval::Value::of_string("hi");
    scope["state::null"] = eval::Value::null();
    scope["state::list"] = eval::Value::of_list({eval::Value::of_int(1)});
    eval::TupleValue tuple;
    tuple.elements.push_back(eval::Value::of_int(1));
    tuple.elements.push_back(eval::Value::of_string("a"));
    scope["state::tuple"] = eval::Value::of_tuple(std::move(tuple));
    scope["state::jsonNull"] = json_null();
    scope["state::jsonBool"] = json_bool(false);
    scope["state::jsonNumber"] = json_number(2.0);
    scope["state::jsonString"] = json_string("s");
    scope["state::jsonArray"] = json_array({json_number(1), json_string("x")});
    scope["state::jsonObject"] = json_object({{"n", json_number(1)}});

    check(string_of(*ir::make_unary("typeof", ref("state::int")), scope, "typeof int") == "number",
          "typeof int is number");
    check(string_of(*ir::make_unary("typeof", ref("state::float")), scope, "typeof float") ==
              "number",
          "typeof float is number");
    check(string_of(*ir::make_unary("typeof", ref("state::bool")), scope, "typeof bool") ==
              "boolean",
          "typeof bool is boolean");
    check(string_of(*ir::make_unary("typeof", ref("state::text")), scope, "typeof string") ==
              "string",
          "typeof string is string");
    check(string_of(*ir::make_unary("typeof", ref("state::null")), scope, "typeof null") ==
              "object",
          "typeof null is object");
    check(string_of(*ir::make_unary("typeof", ref("state::list")), scope, "typeof list") ==
              "object",
          "typeof list is object");
    check(string_of(*ir::make_unary("typeof", ref("state::jsonNumber")), scope,
                    "typeof JSON number") == "number",
          "typeof a JSON number is number");
    check(string_of(*ir::make_unary("typeof", ref("state::jsonString")), scope,
                    "typeof JSON string") == "string",
          "typeof a JSON string is string");
    check(string_of(*ir::make_unary("typeof", ref("state::jsonNull")), scope, "typeof JSON null") ==
              "object",
          "typeof JSON null is object");

    bool_of(*call("isArray", ref("state::list")), scope, true, "Array.isArray(list)");
    bool_of(*call("isArray", ref("state::tuple")), scope, true, "Array.isArray(tuple)");
    bool_of(*call("isArray", ref("state::jsonArray")), scope, true, "Array.isArray(JSON array)");
    bool_of(*call("isArray", ref("state::jsonObject")), scope, false, "Array.isArray(JSON object)");
    bool_of(*call("isArray", ref("state::text")), scope, false, "Array.isArray(string)");
    bool_of(*call("isArray", ref("state::int")), scope, false, "Array.isArray(int)");
    bool_of(*call("isArray", ref("state::null")), scope, false, "Array.isArray(null)");
}

// `in` and member reads over JSON objects and records, including `?.`.
void test_json_narrowing_reads() {
    eval::Scope scope;
    scope["state::doc"] = json_object({{"kind", json_string("dog")}, {"age", json_number(4)}});
    bool_of(*call("mapHas", ref("state::doc"), text("kind")), scope, true,
            "`kind` in a JSON object");
    bool_of(*call("mapHas", ref("state::doc"), text("missing")), scope, false,
            "an absent key is not in a JSON object");
    bool_of(*call("mapHas", ref("state::doc"), text("0")), scope, false,
            "`in` on a non-object JSON value is false");
    const auto member = eval_expr(*ref("state::doc.kind"), scope);
    check(member && member->as_json() != nullptr &&
              member->as_json()->kind == eval::JsonValue::Kind::String &&
              member->as_json()->text == "dog",
          "a dotted read reaches a JSON object member");
    const auto get = eval_expr(*call("mapGet", ref("state::doc"), text("age")), scope);
    check(get && get->as_json() != nullptr && get->as_json()->number == 4.0,
          "mapGet reads a JSON object member");
    const auto missing = eval_expr(*call("mapGet", ref("state::doc"), text("none")), scope);
    check(missing && missing->is_null(), "mapGet of an absent JSON member is null");
    const auto optional = eval_expr(*ir::make_optional_field(ref("state::doc"), "kind"), scope);
    check(optional && optional->as_json() != nullptr && optional->as_json()->text == "dog",
          "a?.b reads a JSON object member");
    bool_of(*ir::make_binary("==", ref("state::doc"), ref("state::doc")), scope, true,
            "two identical JSON values are equal");
    eval::Scope other_scope = scope;
    other_scope["state::doc2"] = json_object({{"kind", json_string("cat")}});
    bool_of(*ir::make_binary("==", ref("state::doc"), ref("state::doc2")), other_scope, false,
            "two different JSON values are not equal");
}

void test_type_guard() {
    eval::Scope scope;
    scope["state::value"] = json_object({{"kind", json_string("dog")}});
    // `v => typeof v === "object" && v.kind === "dog"`, the IR form of a user type guard.
    auto predicate = ir::make_binary(
        "&&", ir::make_binary("==", ir::make_unary("typeof", ref("v")), text("object")),
        ir::make_binary("==", ref("v.kind"), text("dog")));
    auto guard = ir::make_type_guard("v", ref("state::value"), std::move(predicate));
    bool_of(*guard, scope, true, "the type guard holds for a matching JSON object");
    scope["state::value"] = json_object({{"kind", json_string("cat")}});
    bool_of(*ir::make_type_guard("v", ref("state::value"),
                                 ir::make_binary("==", ref("v.kind"), text("dog"))),
            scope, false, "the type guard predicate reads the bound parameter's field");
    scope["state::value"] = json_string("dog");
    bool_of(*ir::make_type_guard(
                "v", ref("state::value"),
                ir::make_binary("==", ir::make_unary("typeof", ref("v")), text("object"))),
            scope, false, "the type guard is false for a non-object");
    scope["state::v"] = eval::Value::of_bool(true);
    const auto non_bool =
        ir::make_type_guard("v", ref("state::v"), ir::make_binary("+", ref("v"), lit(1)));
    eval::Evaluator evaluator;
    const auto bad = evaluator.evaluate(*non_bool, scope);
    check(!bad.has_value() && bad.error().code == "TESSERA_IR_EVAL_TYPE",
          "a non-bool type guard predicate is an EVAL_TYPE error");
}

std::optional<eval::Value> checked_cast(const std::string& target, eval::Value value,
                                        const std::vector<ir::RecordType>* types = nullptr) {
    eval::Scope scope;
    scope["state::v"] = std::move(value);
    return eval_expr(*ir::make_check_cast(target, ref("state::v")), scope, types);
}

void expect_cast_failure(const std::string& target, const eval::Value& value,
                         const std::string& what,
                         const std::vector<ir::RecordType>* types = nullptr) {
    const auto result = checked_cast(target, value, types);
    const bool ok = result && result->as_cast_failure() != nullptr &&
                    result->as_cast_failure()->expected == target &&
                    !result->as_cast_failure()->reason.empty() &&
                    eval::type_name(*result) == "cast-error";
    check(ok, what + " fails as a CastFailure value");
}

// A checked cast to a declared type succeeds on a fitting JSON tree and fails as a value otherwise.
void test_checked_cast() {
    const auto from_int = checked_cast("int", json_number(42.0));
    check(from_int && from_int->as_int() != nullptr && *from_int->as_int() == 42,
          "JSON 42 casts to int");
    expect_cast_failure("int", json_number(1.5), "a fractional JSON number");
    expect_cast_failure("int", json_string("42"), "a JSON string as int");
    expect_cast_failure("int", json_number(1e20), "an out-of-range JSON number");

    const auto from_string = checked_cast("string", json_string("hi"));
    check(from_string && from_string->as_string() != nullptr && *from_string->as_string() == "hi",
          "a JSON string casts to string");
    expect_cast_failure("string", json_number(1), "a JSON number as string");

    const auto from_bool = checked_cast("bool", json_bool(true));
    check(from_bool && from_bool->as_bool() != nullptr && *from_bool->as_bool(),
          "a JSON bool casts to bool");
    expect_cast_failure("bool", json_string("true"), "a JSON string as bool");

    const auto from_double = checked_cast("double", json_number(2.5));
    check(from_double && from_double->as_float() != nullptr && *from_double->as_float() == 2.5,
          "a JSON number casts to double");
    expect_cast_failure("double", json_string("2.5"), "a JSON string as double");

    const auto optional_null = checked_cast("optional<int>", json_null());
    check(optional_null && optional_null->is_null(), "JSON null casts to optional<int>");
    const auto optional_value = checked_cast("optional<int>", json_number(7.0));
    check(optional_value && optional_value->as_int() != nullptr && *optional_value->as_int() == 7,
          "a JSON number casts to optional<int>");
    expect_cast_failure("optional<int>", json_string("x"), "a JSON string as optional<int>");

    const auto list = checked_cast("list<int>", json_array({json_number(1), json_number(2)}));
    check(list && list->as_list() != nullptr && list->as_list()->size() == 2 &&
              *(*list->as_list())[1].as_int() == 2,
          "a JSON array casts to list<int>");
    expect_cast_failure("list<int>", json_array({json_number(1), json_string("x")}),
                        "a JSON array with a bad element as list<int>");
    expect_cast_failure("list<int>", json_number(1), "a JSON number as list<int>");

    const auto tuple =
        checked_cast("tuple<int,string>", json_array({json_number(1), json_string("a")}));
    check(tuple && tuple->as_tuple() != nullptr && tuple->as_tuple()->elements.size() == 2 &&
              *tuple->as_tuple()->elements[0].as_int() == 1 &&
              *tuple->as_tuple()->elements[1].as_string() == "a",
          "a JSON array casts to tuple<int,string>");
    expect_cast_failure("tuple<int,string>", json_array({json_number(1)}),
                        "a short JSON array as a tuple");
    expect_cast_failure("tuple<int,string>", json_array({json_number(1), json_number(2)}),
                        "a tuple with a bad element");

    const auto map = checked_cast("map<string,int>",
                                  json_object({{"a", json_number(1)}, {"b", json_number(2)}}));
    check(map && map->as_map() != nullptr && map->as_map()->entries.size() == 2 &&
              *map->as_map()->find("b")->as_int() == 2,
          "a JSON object casts to map<string,int>");
    expect_cast_failure("map<string,int>", json_object({{"a", json_string("x")}}),
                        "a JSON object with a bad value as map<string,int>");
    expect_cast_failure("map<string,int>", json_array({}), "a JSON array as map<string,int>");

    // A checked cast to a declared record with required and optional members.
    ir::RecordType example;
    example.id = "type::Example";
    example.name = "Example";
    example.members.push_back(ir::RecordMember{"id", "int", false});
    example.members.push_back(ir::RecordMember{"label", "string", true});
    const std::vector<ir::RecordType> types{example};
    const auto record = checked_cast(
        "Example", json_object({{"id", json_number(5)}, {"label", json_string("five")}}), &types);
    check(record && record->as_record() != nullptr && record->as_record()->type == "Example" &&
              record->as_record()->find("id") != nullptr &&
              *record->as_record()->find("id")->as_int() == 5 &&
              *record->as_record()->find("label")->as_string() == "five",
          "a JSON object casts to a declared record");
    const auto omitted = checked_cast("Example", json_object({{"id", json_number(5)}}), &types);
    check(omitted && omitted->as_record() != nullptr &&
              omitted->as_record()->find("label") == nullptr,
          "an omitted optional member is allowed");
    expect_cast_failure("Example", json_object({{"label", json_string("five")}}),
                        "a record missing a required member", &types);
    expect_cast_failure("Example", json_object({{"id", json_string("five")}}),
                        "a record with a bad member", &types);
    expect_cast_failure("MissingRecord", json_object({}), "an undeclared record cast target");

    // `unknown` passes the value through unchanged.
    const auto unknown = checked_cast("unknown", json_number(9.0));
    check(unknown && unknown->as_json() != nullptr && unknown->as_json()->number == 9.0,
          "a cast to unknown keeps the value");

    // A failed cast fed to another cast stays the same failure value.
    auto inner = ir::make_check_cast("int", text("not a number"));
    auto outer = ir::make_check_cast("string", std::move(inner));
    eval::Evaluator evaluator;
    const auto propagated = evaluator.evaluate(*outer, {});
    check(propagated && propagated->as_cast_failure() != nullptr &&
              propagated->as_cast_failure()->expected == "int",
          "a failed cast propagates as the same CastFailure value");
}

// JSON and tuple values describe and compare deterministically.
void test_describe_and_identity() {
    const eval::Value obj = json_object({{"kind", json_string("dog")}, {"age", json_number(4.0)}});
    const std::string described = eval::describe(obj);
    check(described.find("\"kind\"") != std::string::npos &&
              described.find("\"dog\"") != std::string::npos &&
              described.find("\"age\": 4") != std::string::npos,
          "describe prints a JSON object (saw `" + described + "`)");
    check(eval::identical(obj, obj), "an identical JSON object compares equal");
    check(!eval::identical(obj, json_object({{"kind", json_string("cat")}})),
          "a different JSON member is not identical");
    eval::TupleValue one;
    one.elements.push_back(eval::Value::of_int(1));
    eval::TupleValue two;
    two.elements.push_back(eval::Value::of_int(1));
    check(eval::identical(eval::Value::of_tuple(one), eval::Value::of_tuple(two)),
          "equal tuples are identical");
    check(eval::describe(eval::Value::of_tuple(one)) == "(1)", "describe prints a tuple");
}

} // namespace

int main() {
    test_typeof_and_is_array();
    test_json_narrowing_reads();
    test_type_guard();
    test_checked_cast();
    test_describe_and_identity();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "ir_eval_dynamic: ok\n";
    return 0;
}
