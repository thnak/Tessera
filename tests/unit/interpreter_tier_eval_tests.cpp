// SPDX-License-Identifier: MIT
//
// ADR-140 section 2 (#1796): dynamic expressions are parsed for the interpreted tier, lowered to
// the additive IR dynamic kinds and run by the evaluator. Split from interpreter_tier_tests.cpp
// for the 500-line limit.

#include "lowering_test_util.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/expression_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace ir = tessera::compiler::ir;
namespace eval = tessera::compiler::eval;
using lowering_test::MapNames;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "interpreter_tier_eval: " << message << "\n";
        ++failures;
    }
}

std::string codes_of(const std::vector<jsx::Diagnostic>& diagnostics) {
    std::string out;
    for (const jsx::Diagnostic& diagnostic : diagnostics) {
        out += std::string(diagnostic.code) + ";";
    }
    return out;
}

jsx::ModuleParseResult parse_tier(std::string_view source, jsx::Tier tier) {
    jsx::FrontEndOptions options;
    options.tier = tier;
    return jsx::parse_module(source, {}, options);
}

struct InterpretedExpr {
    std::unique_ptr<jsx::ModuleParseResult> parsed;
    std::unique_ptr<jsx::SourceMap> map;
    const jsx::ModuleItem* item = nullptr;

    InterpretedExpr(std::string source, std::string_view target)
        : parsed(
              std::make_unique<jsx::ModuleParseResult>(parse_tier(source, jsx::Tier::Interpreted))),
          map(std::make_unique<jsx::SourceMap>(source)) {
        check(parsed->ok(),
              "the interpreted expression module parses: " + codes_of(parsed->diagnostics));
        if (!parsed->root) {
            return;
        }
        for (const jsx::ModuleItem& candidate : parsed->root->items) {
            if (candidate.kind == jsx::ItemKind::Const && candidate.name == target) {
                item = &candidate;
            }
        }
        check(item != nullptr && item->init != nullptr,
              "the module declares the constant `" + std::string(target) + "`");
    }
};

std::optional<ir::ExprPtr> lower_dynamic(const InterpretedExpr& fixture, std::string_view file,
                                         const lowering::NameResolver& names,
                                         jsx::Tier tier = jsx::Tier::Interpreted) {
    if (fixture.item == nullptr || fixture.item->init == nullptr) {
        return std::nullopt;
    }
    lowering::ExpressionLoweringContext context{*fixture.map, file, &names};
    context.tier = tier;
    const std::vector<std::string> declared{"Box"};
    context.declared_types = &declared;
    std::vector<lowering::TypeGuardBinding> guards;
    if (fixture.parsed->root != nullptr) {
        for (const jsx::ModuleItem& item : fixture.parsed->root->items) {
            if (item.kind == jsx::ItemKind::Helper && item.type &&
                item.type->kind == jsx::TypeKind::Predicate && item.guard_body) {
                guards.push_back(
                    lowering::TypeGuardBinding{item.name, item.type->text, item.guard_body.get()});
            }
        }
    }
    context.type_guards = &guards;
    lowering::ExpressionLoweringResult lowered =
        lowering::lower_expression(*fixture.item->init, context);
    if (tier == jsx::Tier::Interpreted) {
        check(lowered.has_value(), "the dynamic expression lowers: " +
                                       (lowered ? std::string() : codes_of(lowered.error())));
    }
    if (!lowered) {
        return std::nullopt;
    }
    return std::move(*lowered);
}

eval::JsonValue json_object(std::vector<std::pair<std::string, eval::Value>> members) {
    eval::JsonValue value;
    value.kind = eval::JsonValue::Kind::Object;
    value.members = std::move(members);
    return value;
}

eval::JsonValue json_number(double number) {
    eval::JsonValue value;
    value.kind = eval::JsonValue::Kind::Number;
    value.number = number;
    return value;
}

eval::JsonValue json_string(std::string text) {
    eval::JsonValue value;
    value.kind = eval::JsonValue::Kind::String;
    value.text = std::move(text);
    return value;
}

std::optional<eval::Value> evaluate(const ir::Expr& expr, eval::Scope scope,
                                    const std::vector<ir::RecordType>* types = nullptr) {
    eval::Evaluator evaluator;
    evaluator.set_record_types(types);
    auto result = evaluator.evaluate(expr, scope);
    check(result.has_value(),
          "the dynamic IR evaluates: " + (result ? std::string() : result.error().message));
    if (!result) {
        return std::nullopt;
    }
    return *result;
}

void test_dynamic_features_run_in_evaluator() {
    const MapNames names{{"a", "state::a"}};

    // `typeof`: lowered to a unary node and evaluated over a typed and a JSON value.
    {
        const InterpretedExpr fixture("const r = typeof a;\n", "r");
        const auto lowered = lower_dynamic(fixture, "ui/Dyn.tsx", names);
        check(lowered && (*lowered)->kind == ir::ExprKind::Unary && (*lowered)->op == "typeof",
              "`typeof` lowers to a unary node");
        if (lowered) {
            eval::Scope scope;
            scope["state::a"] = eval::Value::of_int(3);
            const auto value = evaluate(**lowered, scope);
            check(value && value->as_string() != nullptr && *value->as_string() == "number",
                  "the evaluator runs `typeof` on an int");
            scope["state::a"] = eval::Value::of_json(json_string("x"));
            const auto json = evaluate(**lowered, scope);
            check(json && json->as_string() != nullptr && *json->as_string() == "string",
                  "the evaluator runs `typeof` on a JSON string");
        }
    }

    // `Array.isArray`: lowered to the `isArray` call and evaluated.
    {
        const InterpretedExpr fixture("const r = Array.isArray(a);\n", "r");
        const auto lowered = lower_dynamic(fixture, "ui/Dyn.tsx", names);
        check(lowered && (*lowered)->kind == ir::ExprKind::Call && (*lowered)->id == "isArray",
              "`Array.isArray` lowers to the `isArray` call");
        if (lowered) {
            eval::Scope scope;
            scope["state::a"] = eval::Value::of_list({eval::Value::of_int(1)});
            const auto list = evaluate(**lowered, scope);
            check(list && list->as_bool() != nullptr && *list->as_bool(),
                  "the evaluator runs `Array.isArray` on a list");
            eval::JsonValue object = json_object({});
            scope["state::a"] = eval::Value::of_json(std::move(object));
            const auto non_array = evaluate(**lowered, scope);
            check(non_array && non_array->as_bool() != nullptr && !*non_array->as_bool(),
                  "the evaluator runs `Array.isArray` on a JSON object");
        }
    }

    // `in`: already the common `mapHas`; it now narrows a JSON object.
    {
        const InterpretedExpr fixture("const r = \"n\" in a;\n", "r");
        const auto lowered = lower_dynamic(fixture, "ui/Dyn.tsx", names);
        check(lowered && (*lowered)->kind == ir::ExprKind::Call && (*lowered)->id == "mapHas",
              "`in` lowers to `mapHas`");
        if (lowered) {
            eval::Scope scope;
            eval::JsonValue doc = json_object({{"n", eval::Value::of_json(json_number(1))}});
            scope["state::a"] = eval::Value::of_json(std::move(doc));
            const auto present = evaluate(**lowered, scope);
            check(present && present->as_bool() != nullptr && *present->as_bool(),
                  "`in` narrows a JSON object member");
            eval::JsonValue other = json_object({{"m", eval::Value::of_int(1)}});
            scope["state::a"] = eval::Value::of_json(std::move(other));
            const auto absent = evaluate(**lowered, scope);
            check(absent && absent->as_bool() != nullptr && !*absent->as_bool(),
                  "`in` is false for an absent JSON member");
        }
    }

    // A checked cast to a declared while running.
    {
        const InterpretedExpr fixture("type Box = { n: int };\nconst r = a as Box;\n", "r");
        const auto lowered = lower_dynamic(fixture, "ui/Dyn.tsx", names);
        check(lowered && (*lowered)->kind == ir::ExprKind::CheckCast && (*lowered)->type == "Box",
              "the declared-type cast lowers to checkCast");
        if (lowered) {
            ir::RecordType box;
            box.id = "type::Box";
            box.name = "Box";
            box.members.push_back(ir::RecordMember{"n", "int", false});
            const std::vector<ir::RecordType> types{box};
            eval::Scope scope;
            eval::JsonValue good = json_object({{"n", eval::Value::of_json(json_number(4))}});
            scope["state::a"] = eval::Value::of_json(std::move(good));
            const auto record = evaluate(**lowered, scope, &types);
            check(record && record->as_record() != nullptr &&
                      record->as_record()->find("n") != nullptr &&
                      *record->as_record()->find("n")->as_int() == 4,
                  "the evaluator converts a fitting JSON object to the declared record");
            scope["state::a"] = eval::Value::of_json(json_string("not a box"));
            const auto failed = evaluate(**lowered, scope, &types);
            check(failed && failed->as_cast_failure() != nullptr,
                  "a failed checked cast is a value, not an evaluation error");
        }
    }

    // A user type guard: lowered to typeGuard and evaluated with the argument bound.
    {
        const InterpretedExpr fixture("type Box = { n: int };\n"
                                      "function isBox(v: unknown): v is Box {\n"
                                      "  return typeof v === \"object\" && v.kind === \"dog\";\n"
                                      "}\n"
                                      "const r = isBox(a);\n",
                                      "r");
        const auto lowered = lower_dynamic(fixture, "ui/Dyn.tsx", names);
        check(lowered && (*lowered)->kind == ir::ExprKind::TypeGuard && (*lowered)->id == "v" &&
                  (*lowered)->operands.size() == 2,
              "a user type guard lowers to typeGuard");
        if (lowered) {
            eval::Scope scope;
            eval::JsonValue dog = json_object({{"kind", eval::Value::of_json(json_string("dog"))}});
            scope["state::a"] = eval::Value::of_json(std::move(dog));
            const auto holds = evaluate(**lowered, scope);
            check(holds && holds->as_bool() != nullptr && *holds->as_bool(),
                  "the evaluator runs a user type guard: true for a matching object");
            eval::JsonValue cat = json_object({{"kind", eval::Value::of_json(json_string("cat"))}});
            scope["state::a"] = eval::Value::of_json(std::move(cat));
            const auto misses = evaluate(**lowered, scope);
            check(misses && misses->as_bool() != nullptr && !*misses->as_bool(),
                  "the evaluator runs a user type guard: false for a non-matching object");
        }
    }

    // Compiled mode: the same `typeof` is not lowered; the parser already rejected it.
    {
        const InterpretedExpr fixture("const r = typeof a;\n", "r");
        const auto lowered = lower_dynamic(fixture, "ui/Dyn.tsx", names, jsx::Tier::Compiled);
        check(!lowered, "`typeof` does not lower for the compiled tier");
    }
}

// A whole interpreted component exercises the context plumbing of lowering: hook/node lowering
// sees the unit's tier, its type guard helpers and its declared types.
} // namespace

int main() {
    test_dynamic_features_run_in_evaluator();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "interpreter_tier_eval: ok\n";
    return 0;
}
