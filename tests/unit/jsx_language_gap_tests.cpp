// SPDX-License-Identifier: MIT

// ADR-111 items 1-5 at the parser: a block-body `useMemo` of `const` locals and one `return` is
// folded into the single expression it computes, any other block is left for the rules to reject,
// and a bare `number` names the likely `int` or `float` from the name it is written for.

#include "jsx_test_util.hpp"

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

    const auto typed = parse_module(
        memo_component("{ const found: string[] = rows.filter((r) => r.startsWith(query)); "
                       "return found; }"));
    check_eq(codes(typed), "", "a typed local parses");
    check(folded(typed), "a typed local is folded");
}

void test_block_memo_refusals() {
    const char* const unsafe[] = {
        "{ if (query) { return 1; } return 2; }",                       // control flow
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

// The forms ADR-111 keeps rejected say why, with a stable code and the form that works today.
void test_rejected_forms_name_their_fix() {
    const auto array_spread = parse_expression("[...xs, \"b\"]");
    check_eq(codes(array_spread), "TESSERA_JSX_SUBSET_SPREAD;", "an array spread has its own code");
    check(first_diag(array_spread).suggestion.find("ADR-111 item 3") != std::string::npos,
          "the array spread help names the decision");

    const auto set_type = parse_module("type P = { picked: Set<string> };");
    check_eq(codes(set_type), "TESSERA_JSX_TYPE_MAP;",
             "a Set type shares the keyed-collection code");
    check(first_diag(set_type).suggestion.find("T[]") != std::string::npos,
          "the Set help says to use a list");

    const auto loop =
        parse_module("function A({ ids }: { ids: string[] }) {\n"
                     "  const run = () => { for (const id of ids) { setLast(id); } };\n"
                     "  return <div onClick={run} />;\n"
                     "}");
    check_eq(codes(loop), "TESSERA_JSX_SUBSET_STATEMENT;",
             "a handler loop is a statement rejection");
    check(first_diag(loop).suggestion.find("ADR-111 item 1") != std::string::npos,
          "the loop help names the decision");
}

} // namespace

int main() {
    test_block_memo_folds();
    test_block_memo_refusals();
    test_number_hint_by_name();
    test_rejected_forms_name_their_fix();
    return finish("jsx block memo tests");
}
