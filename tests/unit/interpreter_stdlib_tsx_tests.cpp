// SPDX-License-Identifier: MIT
//
// ADR-140 section 3.3 (#1798): end-to-end interpreted TSX for the standard library — array and
// string methods, `Math`, object literals, JSON, dynamic member/index reads, optional chaining,
// destructuring, template literals, `Date` and `Intl`. Each sample lowers, validates and builds a
// scene; compiled-tier rejections that stay unchanged are pinned at the end.

#include "scene_build.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "interpreter_stdlib_tsx: " << message << "\n";
        ++failures;
    }
}

void collect_texts(const tessera::ui::Node& node, std::vector<std::string>& out) {
    if (const auto& paint = node.paint_data();
        paint && paint->kind == tessera::ui::PaintKind::Text && !paint->text.empty()) {
        out.push_back(paint->text);
    }
    for (const auto& child : node.children()) {
        if (child) {
            collect_texts(*child, out);
        }
    }
}

bool has_index_get(const ir::Expr* expr) {
    if (expr == nullptr) {
        return false;
    }
    if (expr->kind == ir::ExprKind::Call && expr->id == "indexGet") {
        return true;
    }
    for (const ir::ExprPtr& operand : expr->operands) {
        if (has_index_get(operand.get())) {
            return true;
        }
    }
    for (const ir::TemplatePart& part : expr->parts) {
        if (has_index_get(part.expr.get())) {
            return true;
        }
    }
    for (const ir::RecordField& field : expr->fields) {
        if (has_index_get(field.value.get())) {
            return true;
        }
    }
    return false;
}

bool has_index_get(const ir::Action& action) {
    if (has_index_get(action.value.get()) || has_index_get(action.guard.get())) {
        return true;
    }
    for (const ir::ExprPtr& argument : action.args) {
        if (has_index_get(argument.get())) {
            return true;
        }
    }
    for (const ir::Action& nested : action.then_actions) {
        if (has_index_get(nested)) {
            return true;
        }
    }
    for (const ir::Action& nested : action.else_actions) {
        if (has_index_get(nested)) {
            return true;
        }
    }
    for (const ir::Action& nested : action.catch_actions) {
        if (has_index_get(nested)) {
            return true;
        }
    }
    for (const ir::Action& nested : action.finally_actions) {
        if (has_index_get(nested)) {
            return true;
        }
    }
    return false;
}

struct SceneOutcome {
    std::string error;
    std::vector<std::string> texts;
    ir::IrModule module;
};

SceneOutcome evaluate_scene(std::string_view source, jsx::Tier tier = jsx::Tier::Interpreted) {
    SceneOutcome out;
    jsx::FrontEndOptions options;
    options.tier = tier;
    jsx::ModuleParseResult parsed = jsx::parse_module(source, {}, options);
    if (!parsed.ok() || parsed.root == nullptr) {
        out.error = parsed.diagnostics.empty() ? "parse failed"
                                               : std::string(parsed.diagnostics.front().code) +
                                                     ": " + parsed.diagnostics.front().message;
        return out;
    }
    jsx::SourceMap map(source);
    rules::AnalyzedModule analyzed = rules::analyze_module(*parsed.root, map);
    if (analyzed.has_errors()) {
        out.error = std::string(analyzed.diagnostics.front().code) + ": " +
                    analyzed.diagnostics.front().message;
        return out;
    }
    lowering::ModuleSource module_source{"ui/Test.tsx", parsed.root.get(), &analyzed, &map};
    const std::vector<lowering::ModuleSource> sources{module_source};
    auto lowered = lowering::lower_project(sources, "test");
    if (!lowered) {
        out.error = lowered.error().empty() ? "lower failed"
                                            : std::string(lowered.error().front().code) + ": " +
                                                  lowered.error().front().message;
        return out;
    }
    out.module.name = lowered->name;
    out.module.components = std::move(lowered->components);
    out.module.bindings = std::move(lowered->bindings);
    out.module.stylesheets = std::move(lowered->stylesheets);
    out.module.types = std::move(lowered->types);
    out.module.stores = std::move(lowered->stores);
    out.module.dynamic_features = std::move(lowered->dynamic_features);
    auto identity = tessera::compiler::ids::assign_identity(out.module, "test");
    if (!identity) {
        out.error = identity.error().message;
        return out;
    }
    const auto diagnostics = ir::validate(out.module);
    if (!diagnostics.empty()) {
        out.error = std::string(diagnostics.front().code) + ": " + diagnostics.front().message;
        return out;
    }
    const auto component =
        std::find_if(out.module.components.begin(), out.module.components.end(),
                     [](const ir::Component& candidate) { return candidate.name == "A"; });
    if (component == out.module.components.end()) {
        out.error = "component A not found";
        return out;
    }
    tessera::ui::Node root(1);
    eval::Scope scope;
    tessera::compiler::codegen::cli::InstanceScopes instances;
    tessera::compiler::codegen::cli::SceneBuildResult built =
        tessera::compiler::codegen::cli::build_scene(*component, root, scope, &out.module,
                                                     &instances);
    if (!built.error.empty()) {
        out.error = built.error;
        return out;
    }
    collect_texts(root, out.texts);
    return out;
}

bool has_text(const SceneOutcome& outcome, std::string_view text) {
    return std::find(outcome.texts.begin(), outcome.texts.end(), text) != outcome.texts.end();
}

void expect_scene(std::string_view source, std::initializer_list<std::string_view> texts,
                  std::string_view label) {
    const SceneOutcome outcome = evaluate_scene(source);
    if (!outcome.error.empty()) {
        check(false, std::string(label) + ": " + outcome.error);
        return;
    }
    for (const std::string_view text : texts) {
        check(
            has_text(outcome, text),
            std::string(label) + " expected text `" + std::string(text) + "`: " + [&] {
                std::string got;
                for (const std::string& candidate : outcome.texts) {
                    got += "[" + candidate + "]";
                }
                return got;
            }());
    }
    check(std::find(outcome.module.dynamic_features.begin(), outcome.module.dynamic_features.end(),
                    "stdlib") != outcome.module.dynamic_features.end(),
          std::string(label) + " records the stdlib dynamic feature");
}

void test_array_and_string_methods() {
    constexpr std::string_view source = R"tsx(export function A() {
  return (
    <View>
      <Text>{[1, 2, 3].join("-")}</Text>
      <Text>{"abc".repeat(2)}</Text>
      <Text>{"7".padStart(3, "0")}</Text>
      <Text>{[3, 1, 2].toSorted((a, b) => a - b).join(",")}</Text>
      <Text>{[1, 2].concat([3, 4], 5).join(" ")}</Text>
      <Text>{"a-b".replaceAll("-", ":")}</Text>
      <Text>{[1, 2, 3].slice(1).join("")}</Text>
      <Text>{"é".codePointAt(0)}</Text>
      <Text>{"a".localeCompare("b")}</Text>
      <Text>{[1, 2, 3].toReversed().join("")}</Text>
      <Text>{[1, 2, 3].toSpliced(1, 1, 9).join("")}</Text>
      <Text>{[1, 2, 3].with(1, 9).join("")}</Text>
      <Text>{JSON.parse("[1, [2, [3]]]").flat(2).join("")}</Text>
      <Text>{[1, 2].flatMap((x) => [x, x * 10]).join(",")}</Text>
      <Text>{Array.from("ab").join("|")}</Text>
      <Text>{Object.values({ a: 1, b: 2 }).join(",")}</Text>
      <Text>{[1, 2, 3].at(-1)}</Text>
      <Text>{[1, 2, 3].findLast((x) => x < 3)}</Text>
      <Text>{[1, 2, 3].every((x) => x > 0) ? "y" : "n"}</Text>
    </View>
  );
})tsx";
    expect_scene(source,
                 {"1-2-3", "abcabc", "007", "1,2,3", "1 2 3 4 5", "a:b", "23", "233", "-1", "321",
                  "193", "193", "123", "1,10,2,20", "a|b", "1,2", "3", "2", "y"},
                 "array and string methods");
}

void test_math_and_callbacks() {
    constexpr std::string_view source = R"tsx(export function A() {
  const xs = [4, 1, 3];
  return (
    <View>
      <Text>{Math.max(1, 5, 3)}</Text>
      <Text>{Math.min(1, 5, 3)}</Text>
      <Text>{Math.sqrt(9).toFixed(1)}</Text>
      <Text>{xs.map((x) => x * 2).join(",")}</Text>
      <Text>{xs.filter((x) => x > 1).length}</Text>
      <Text>{xs.find((x) => x > 2)}</Text>
      <Text>{xs.some((x) => x === 4) ? "yes" : "no"}</Text>
      <Text>{xs.reduce((acc, x) => acc + x, 0)}</Text>
    </View>
  );
})tsx";
    expect_scene(source, {"5", "1", "3.0", "8,2,6", "2", "4", "yes", "8"},
                 "Math and callback methods");
}

void test_object_literals_and_json() {
    constexpr std::string_view source = R"tsx(export function A() {
  const base = { a: 1, b: 2 };
  const copy = { ...base, b: 9, c: 3 };
  const doc = JSON.parse("{\"name\":\"Ada\",\"items\":[10,20]}");
  const { name, items: xs } = doc;
  const entries = Object.entries(copy);
  return (
    <View>
      <Text>{copy.a}:{copy.b}:{copy.c}</Text>
      <Text>{name}</Text>
      <Text>{xs[1]}</Text>
      <Text>{doc?.missing ?? "none"}</Text>
      <Text>{xs?.[0] ?? "-"}</Text>
      <Text>{entries.length}:{Object.keys(copy).join("|")}</Text>
      <Text>{JSON.stringify(JSON.parse("[1, true, null]"))}</Text>
    </View>
  );
})tsx";
    expect_scene(source, {"1:9:3", "Ada", "20", "none", "10", "3:a|b|c", "[1,true,null]"},
                 "object literals, JSON and destructuring");
}

void test_multiple_object_spreads() {
    constexpr std::string_view source = R"tsx(export function A() {
  const base = { a: 1, b: 2 };
  const extra = { b: 9, c: 3, d: 4 };
  const merged = { ...base, x: 0, ...extra, a: 7 };
  const fromNull = { ...null, k: 1 };
  const json = JSON.parse("{\"m\":1,\"n\":2}");
  const mixed = { ...json, ...extra };
  return (
    <View>
      <Text>{JSON.stringify(merged)}</Text>
      <Text>{JSON.stringify(fromNull)}</Text>
      <Text>{JSON.stringify(mixed)}</Text>
      <Text>{Object.keys(merged).join("|")}</Text>
    </View>
  );
})tsx";
    expect_scene(source,
                 {"{\"a\":7,\"b\":9,\"x\":0,\"c\":3,\"d\":4}", "{\"k\":1}",
                  "{\"m\":1,\"n\":2,\"b\":9,\"c\":3,\"d\":4}", "a|b|x|c|d"},
                 "multiple and interior object spreads");
}

void test_date_and_intl() {
    constexpr std::string_view source = R"tsx(export function A() {
  const epoch = new Date(0);
  const iso = new Date("2024-02-29T12:34:56.789Z");
  return (
    <View>
      <Text>{epoch.toISOString()}</Text>
      <Text>{iso.getUTCFullYear()}:{iso.getUTCMonth()}:{iso.getUTCDate()}</Text>
      <Text>{new Intl.NumberFormat("en-US", { style: "percent" }).format(0.25)}</Text>
      <Text>{new Intl.NumberFormat("en-US", { style: "currency", currency: "USD" }).format(12.5)}</Text>
      <Text>{new Intl.DateTimeFormat("en-US", { dateStyle: "short", timeZone: "UTC" }).format(epoch)}</Text>
    </View>
  );
})tsx";
    expect_scene(source, {"1970-01-01T00:00:00.000Z", "2024:1:29", "25%", "USD 12.50", "1/1/1970"},
                 "Date and Intl");
}

void test_template_literals() {
    constexpr std::string_view source = R"tsx(export function A() {
  const xs = [1, 2, 3];
  const name = "Tess";
  return <View><Text>{`${name}:${xs.length}:${Math.max(2, 7)}`}</Text></View>;
})tsx";
    expect_scene(source, {"Tess:3:7"}, "template literal with stdlib values");
}

void test_destructured_parameters() {
    constexpr std::string_view source = R"tsx(export function A() {
  const rows = [{ id: 1, name: "Ada" }, { id: 2, name: "Bob" }];
  const label = ({ id, name }) => `${name}#${id}`;
  const renamed = ({ id: code, name: who }) => who + code;
  const nested = ({ user: { name } }) => name;
  const pair = ([a, b]) => a + "-" + b;
  const skipped = ([, second]) => second;
  const mixedPair = ([first, { second }]) => first + second;
  const withBody = ({ a, b }) => {
    const sum = a + b;
    return sum * 2;
  };
  const mixed = rows.map(({ name }, index) => name + index).join(",");
  return (
    <View>
      <Text>{rows.map(({ name, id }) => `${name}${id}`).join(",")}</Text>
      <Text>{label(rows[0])}</Text>
      <Text>{renamed(rows[1])}</Text>
      <Text>{nested({ user: { name: "Cy" } })}</Text>
      <Text>{pair([3, 4])}</Text>
      <Text>{skipped([1, 2])}</Text>
      <Text>{mixedPair([1, { second: 2 }])}</Text>
      <Text>{mixed}</Text>
      <Text>{withBody({ a: 2, b: 3 })}</Text>
      <Text>{rows.map(({ id: value }) => value * 10).join("|")}</Text>
      <Text>{rows.filter(({ name }) => name === "Ada").length}</Text>
    </View>
  );
})tsx";
    expect_scene(
        source,
        {"Ada1,Bob2", "Ada#1", "Bob2", "Cy", "3-4", "2", "3", "Ada0,Bob1", "10", "10|20", "1"},
        "destructured arrow parameters");
    const SceneOutcome duplicate = evaluate_scene(R"tsx(export function A() {
  const f = ({ a }, { a }) => a;
  return <Text>{f({ a: 1 }, { a: 2 })}</Text>;
})tsx");
    check(duplicate.error.starts_with("TESSERA_IR_MALFORMED"),
          "a duplicated destructured local is malformed: " + duplicate.error);
    const SceneOutcome handler = evaluate_scene(R"tsx(export function A() {
  const [n, setN] = useState<int>(0);
  return (
    <View>
      <Button onClick={({ button: b }) => { setN(b); }}>Set</Button>
      <View onPointerDown={({ x, y }) => { setN(x + y); }} />
      <Button onClick={([first, second]) => { setN(first + second); }}>Pair</Button>
      <View onPointerDown={([, { x }]) => { setN(x); }} />
      <Text>{n}</Text>
    </View>
  );
})tsx");
    check(handler.error.empty(),
          "a destructured event handler parameter lowers and validates: " + handler.error);
    // The array patterns must read through `indexGet`, not silently drop the binding.
    int index_reads = 0;
    for (const ir::Component& component : handler.module.components) {
        for (const ir::Handler& records : component.handlers) {
            for (const ir::Action& action : records.actions) {
                index_reads += has_index_get(action) ? 1 : 0;
            }
        }
    }
    check(index_reads >= 2, "array-destructured handler parameters lower to indexGet chains");
    const SceneOutcome compiled = evaluate_scene(
        R"tsx(export function A() {
  const f = ({ a }) => a;
  return <Text>{f({ a: 1 })}</Text>;
})tsx",
        jsx::Tier::Compiled);
    check(!compiled.error.empty(), "the compiled tier still rejects destructured arrow parameters");
}

void test_compiled_tier_keeps_its_rejections() {
    const SceneOutcome join = evaluate_scene(
        R"tsx(export function A() { const xs = [1, 2]; return <Text>{xs.join(",")}</Text>; })tsx",
        jsx::Tier::Compiled);
    check(join.error.starts_with("TESSERA_JSX_SUBSET_ARRAY_METHOD"),
          "compiled tier still rejects .join with the subset code");
    const SceneOutcome date = evaluate_scene(
        R"tsx(export function A() { const d = new Date(); return <Text>{"x"}</Text>; })tsx",
        jsx::Tier::Compiled);
    check(date.error.starts_with("TESSERA_JSX_SUBSET_CLASS"),
          "compiled tier still rejects `new Date` with the class code");
    const SceneOutcome interior = evaluate_scene(
        R"tsx(export function A() { const b = { a: 1 }; const c = { x: 1, ...b };
          return <Text>{"x"}</Text>; })tsx",
        jsx::Tier::Compiled);
    check(interior.error.starts_with("TESSERA_JSX_SUBSET_LITERAL"),
          "compiled tier still rejects an interior object spread");
    const SceneOutcome repeated = evaluate_scene(
        R"tsx(export function A() { const a = { a: 1 }; const b = { b: 2 };
          const c = { ...a, ...b }; return <Text>{"x"}</Text>; })tsx",
        jsx::Tier::Compiled);
    check(repeated.error.starts_with("TESSERA_JSX_SUBSET_LITERAL"),
          "compiled tier still rejects repeated object spreads");
}

} // namespace

int main() {
    test_array_and_string_methods();
    test_math_and_callbacks();
    test_object_literals_and_json();
    test_multiple_object_spreads();
    test_date_and_intl();
    test_template_literals();
    test_destructured_parameters();
    test_compiled_tier_keeps_its_rejections();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "interpreter_stdlib_tsx: ok\n";
    return 0;
}
