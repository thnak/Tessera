// SPDX-License-Identifier: MIT

// ADR-111 items 1-5 at the parser: a block-body `useMemo` of `const` locals and one `return` is
// folded into the single expression it computes, any other block is left for the rules to reject,
// and a bare `number` names the likely `int` or `float` from the name it is written for.

#include "jsx_test_util.hpp"

#include <algorithm>
#include <string>
#include <string_view>

namespace {

using namespace jsx_test;
using namespace tessera::compiler::jsx;

std::string memo_component(std::string_view memo_body) {
    return "function A({ rows }: { rows: string[] }) {\n"
           "  const [query, setQuery] = useState<string>(\"\");\n"
           "  const v = useMemo(() => " +
           std::string(memo_body) +
           ", [rows, query]);\n"
           "  return <div>{v}</div>;\n"
           "}";
}

// The initializer of the memo statement (the second statement of the body), or null.
const Expr* memo_init(const ModuleParseResult& result) {
    if (result.root && result.root->items.size() == 1 && result.root->items[0].body.size() >= 2) {
        return result.root->items[0].body[1].init.get();
    }
    return nullptr;
}

bool folded(const ModuleParseResult& result) {
    const Expr* init = memo_init(result);
    return init != nullptr && !(init->kind == ExprKind::Call && !init->operands.empty() &&
                                init->operands[0]->kind == ExprKind::Identifier &&
                                init->operands[0]->text == "useMemo");
}

void test_block_memo_folds() {
    const std::string one_source = memo_component("{ const n = query; return n; }");
    const auto one = parse_module(one_source);
    check_eq(codes(one), "", "a block memo of one local parses");
    check(folded(one), "a one-local block memo is folded");
    const Expr* init = memo_init(one);
    check(init != nullptr && init->kind == ExprKind::Identifier && init->text == "query",
          "the local is inlined into the returned expression");
    check(init != nullptr && init->span.offset == one_source.find("query; return"),
          "the inlined read keeps the span of the initializer text it spells");

    // A later local reads an earlier one: reverse-order substitution resolves the chain.
    const auto chain =
        parse_module(memo_component("{ const a = query; const b = a + \"!\"; return b + a; }"));
    check(folded(chain), "a chain of locals is folded");
    const Expr* top = memo_init(chain);
    check(top != nullptr && top->kind == ExprKind::Binary && top->text == "+",
          "the chain's result is the returned binary expression");
    if (top != nullptr && top->operands.size() == 2) {
        // b + a -> (query + "!") + query: no identifier named a or b remains.
        check(top->operands[0]->kind == ExprKind::Binary, "the left operand inlined b");
        check(top->operands[1]->kind == ExprKind::Identifier && top->operands[1]->text == "query",
              "the right operand inlined a");
    }

    const auto none = parse_module(memo_component("{ return query; }"));
    check(folded(none), "a block of only a return is folded");

    // Issue #1533: a record spread or computed key in a memo local folds like any other value.
    const auto spread =
        parse_module(memo_component("{ const copy = { ...rows, first: query }; return copy; }"));
    check(folded(spread), "a block memo object spread is folded");
    const Expr* spread_init = memo_init(spread);
    check(spread_init != nullptr && spread_init->kind == ExprKind::Object &&
              spread_init->spread_base != nullptr,
          "the folded object keeps its spread base");
    const auto computed =
        parse_module(memo_component("{ const copy = { ...rows, [query]: \"x\" }; return copy; }"));
    check(folded(computed), "a block memo computed key is folded");
    const Expr* computed_init = memo_init(computed);
    check(computed_init != nullptr && computed_init->kind == ExprKind::Object &&
              !computed_init->computed_keys.empty(),
          "the folded object keeps its computed key");

    const auto typed = parse_module(
        memo_component("{ const found: string[] = rows.filter((r) => r.startsWith(query)); "
                       "return found; }"));
    check_eq(codes(typed), "", "a typed local parses");
    check(folded(typed), "a typed local is folded");
}

void test_block_memo_refusals() {
    const char* const unsafe[] = {
        "{ for (const r of rows) { return r; } return query; }",        // a loop (slice D keeps it
                                                                        // refused)
        "{ const a = query; const a = rows; return a; }",               // a repeated local
        "{ const r = query; return rows.filter((r) => r === \"x\"); }", // a shadowing parameter
        "{ const a = query; }",                                         // no return
        "{ const a = query; return <b>{a}</b>; }",                      // markup
    };
    for (const char* const body : unsafe) {
        const auto result = parse_module(memo_component(body));
        check(!folded(result), std::string("left alone: ") + body);
    }
}

void test_number_hint_by_name() {
    const auto help = [](std::string_view source) {
        const auto result = parse_module(source);
        return result.diagnostics.empty() ? std::string("<none>")
                                          : result.diagnostics.front().suggestion;
    };
    check_eq(help("type P = { count: number };"), "`count` is likely a whole number: write `int`",
             "a count is an int");
    check_eq(help("type P = { pageSize: number };"),
             "`pageSize` is likely a whole number: write `int`", "camelCase words are split");
    check_eq(help("type P = { price: number };"), "`price` is likely a measure: write `float`",
             "a price is a float");
    check_eq(help("type P = { itemWidth: number };"),
             "`itemWidth` is likely a measure: write `float`", "a measure word wins");
    check_eq(help("type P = { thing: number };"),
             "write `int` for a whole number (a count, index or id) or `float` for a measure "
             "(`thing` gives no hint)",
             "an unknown name keeps the neutral hint");
    check_eq(help("function A() { const [total, setTotal] = useState<number>(0); "
                  "return <div />; }"),
             "`total` is likely a whole number: write `int`", "a state variable names itself");
    check_eq(help("type P = { ids: number[] };"), "`ids` is likely a whole number: write `int`",
             "a plural matches its singular");
    // The code is unchanged: only the help text is richer.
    check_eq(codes(parse_module("type P = { count: number };")), "TESSERA_JSX_TYPE_NUMBER;",
             "the diagnostic code is stable");
}

// ADR-111 items 1, 3 and 4 are accepted at the parser; the forms around them that stay rejected
// say why, with a stable code and the form that works.
void test_collection_forms() {
    check_eq(codes(parse_expression("[...xs, \"b\"]")), "", "an array spread parses");
    check_eq(codes(parse_module("type P = { picked: Set<string> };")), "", "Set<T> is a type");
    check_eq(codes(parse_module("type P = { picked: Set };")), "TESSERA_JSX_TYPE_MAP;",
             "a Set without its element type is the keyed-collection code");
    check_eq(codes(parse_module("type P = { m: Map<string, int> };")), "",
             "Map<string, T> is the map type (ADR-111 item 4)");
    check_eq(codes(parse_module("type P = { m: Map<int, int> };")), "TESSERA_JSX_TYPE_MAP;",
             "another key type stays rejected");
    check_eq(codes(parse_expression("new Map()")), "", "new Map() parses");
    check_eq(codes(parse_expression("new WeakMap()")), "TESSERA_JSX_TYPE_MAP;",
             "new WeakMap is the map code");
    const auto new_date = parse_expression("new Date()");
    check_eq(codes(new_date), "TESSERA_JSX_SUBSET_CLASS;", "another `new` stays a class rejection");
    check(first_diag(new_date).suggestion.find("new Set") != std::string::npos,
          "and names new Set");

    const auto loop =
        parse_module("function A({ ids }: { ids: string[] }) {\n"
                     "  const run = () => { for (const id of ids) { setLast(id); } };\n"
                     "  return <div onClick={run} />;\n"
                     "}");
    check_eq(codes(loop), "", "a handler for...of parses");
    // Issue #1533: an in-loop jump parses; outside a loop and labeled it stays rejected by name.
    const auto jump = parse_module("function A({ ids }: { ids: string[] }) {\n"
                                   "  const run = () => { for (const id of ids) { break; } };\n"
                                   "  return <div onClick={run} />;\n"
                                   "}");
    check_eq(codes(jump), "", "an in-loop break parses");
    const auto stray = parse_module("function A() {\n"
                                    "  const run = () => { break; };\n"
                                    "  return <div onClick={run} />;\n"
                                    "}");
    check_eq(codes(stray), "TESSERA_JSX_SUBSET_STATEMENT;", "a break outside a loop is rejected");
    check(std::find_if(stray.diagnostics.begin(), stray.diagnostics.end(),
                       [](const Diagnostic& diagnostic) {
                           return (diagnostic.message + diagnostic.suggestion)
                                      .find("for (const item of list)") != std::string::npos;
                       }) != stray.diagnostics.end(),
          "the stray jump help names the supported loop form");
    const auto labeled = parse_module("function A({ ids }: { ids: string[] }) {\n"
                                      "  const run = () => { for (const id of ids) { break done; } "
                                      "};\n"
                                      "  return <div onClick={run} />;\n"
                                      "}");
    check_eq(codes(labeled), "TESSERA_JSX_SUBSET_STATEMENT;", "a labeled break is rejected");
}

// Issue #1533: the constrained accumulating loop (`let` + `for...of` + accumulator update) is
// folded to `const name = source.reduce((name, item) => ..., init)`. Other `let` forms keep
// TESSERA_JSX_SUBSET_MUTATION with a help line naming the accumulator form.
void test_accumulating_loop_fold() {
    const auto folded = parse_module("function A({ rows }: { rows: int[] }) {\n"
                                     "  const [total, setTotal] = useState<int>(0);\n"
                                     "  const run = () => {\n"
                                     "    let sum = 0;\n"
                                     "    for (const row of rows) {\n"
                                     "      if (row > 0) { sum += row; }\n"
                                     "    }\n"
                                     "    setTotal(sum);\n"
                                     "  };\n"
                                     "  return <div onClick={run} />;\n"
                                     "}");
    check_eq(codes(folded), "", "an accumulating sum parses");
    // The handler arrow's statements are [Const, Call]; the let and for became one Const whose
    // initializer is a `.reduce(...)` call.
    check(folded.root != nullptr && folded.root->items.size() == 1 &&
              folded.root->items[0].body.size() >= 2,
          "the component body parsed");
    if (folded.root != nullptr && folded.root->items.size() == 1 &&
        folded.root->items[0].body.size() >= 2) {
        const Expr* arrow = folded.root->items[0].body[1].init.get();
        if (arrow != nullptr && arrow->kind == ExprKind::Arrow && arrow->operands.size() == 2) {
            const Expr& local = *arrow->operands[0];
            check(local.kind == ExprKind::Const && local.text == "sum",
                  "the let and loop fold into one const local");
            const Expr* call = local.operands.empty() ? nullptr : local.operands[0].get();
            check(call != nullptr && call->kind == ExprKind::Call && call->operands.size() == 3 &&
                      call->operands[0] && call->operands[0]->kind == ExprKind::Member &&
                      call->operands[0]->text == "reduce",
                  "the local is a reduce call");
        } else {
            check(false, "the handler arrow has two statements (the folded local and the setter)");
        }
    }
    const auto compound = parse_module("function A({ rows }: { rows: int[] }) {\n"
                                       "  const [n, setN] = useState<int>(0);\n"
                                       "  const run = () => { let acc = 1; for (const x of rows) { "
                                       "acc = acc * x; } setN(acc); };\n"
                                       "  return <div onClick={run} />;\n"
                                       "}");
    check_eq(codes(compound), "", "an assigned accumulation parses");
    const auto typed = parse_module("function A({ rows }: { rows: int[] }) {\n"
                                    "  const [n, setN] = useState<int>(0);\n"
                                    "  const run = () => { let acc: int = 0; for (const x of rows) "
                                    "{ acc -= x; } setN(acc); };\n"
                                    "  return <div onClick={run} />;\n"
                                    "}");
    check_eq(codes(typed), "", "a typed compound accumulation parses");

    const auto lone_let = parse_module("function A() {\n"
                                       "  const run = () => { let x = 1; setN(x); };\n"
                                       "  return <div onClick={run} />;\n"
                                       "}");
    check_eq(codes(lone_let), "TESSERA_JSX_SUBSET_MUTATION;",
             "a let without its loop stays rejected");
    check(!lone_let.diagnostics.empty() &&
              lone_let.diagnostics.front().suggestion.find("rows.reduce") != std::string::npos,
          "the let help names the accumulator and reduce forms");
    const auto side_effect_body = parse_module(
        "function A({ rows }: { rows: int[] }) {\n"
        "  const [n, setN] = useState<int>(0);\n"
        "  const run = () => { let acc = 0; for (const x of rows) { setN(x); } setN(acc); };\n"
        "  return <div onClick={run} />;\n"
        "}");
    check_eq(codes(side_effect_body), "TESSERA_JSX_SUBSET_MUTATION;",
             "an accumulating loop body with a setter stays rejected");
    const auto shadow = parse_module(
        "function A({ rows }: { rows: int[] }) {\n"
        "  const [n, setN] = useState<int>(0);\n"
        "  const run = () => { let x = 0; for (const x of rows) { x += 1; } setN(x); };\n"
        "  return <div onClick={run} />;\n"
        "}");
    check_eq(codes(shadow), "TESSERA_JSX_SUBSET_MUTATION;",
             "a loop item shadowing the accumulator stays rejected");
    const auto indexed = parse_module(
        "function A({ rows }: { rows: int[] }) {\n"
        "  const [n, setN] = useState<int>(0);\n"
        "  const run = () => { let acc = 0; for (let i = 0; i < 3; i++) { acc += rows[i]; } "
        "setN(acc); };\n"
        "  return <div onClick={run} />;\n"
        "}");
    check_eq(codes(indexed), "TESSERA_JSX_SUBSET_STATEMENT;",
             "a classic for head after let names the supported const loop");
    // A component body still rejects `let` with the plain mutation help.
    const auto component_body = parse_module("function A() { let x = 1; return <div />; }");
    check_eq(codes(component_body), "TESSERA_JSX_SUBSET_MUTATION;",
             "a component-body let stays rejected");
}

} // namespace

int main() {
    test_block_memo_folds();
    test_block_memo_refusals();
    test_number_hint_by_name();
    test_collection_forms();
    test_accumulating_loop_fold();
    return finish("jsx block memo tests");
}
