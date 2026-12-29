// SPDX-License-Identifier: MIT

#include "jsx_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace jsx_test;
using namespace tessera::compiler::jsx;

void test_precedence_and_associativity() {
    check_eq(dump_expr("1 + 2 * 3"), "(binary + (num 1) (binary * (num 2) (num 3)))",
             "* binds tighter than +");
    check_eq(dump_expr("a - b - c"), "(binary - (binary - (id a) (id b)) (id c))",
             "left associative");
    check_eq(dump_expr("a || b && c"), "(binary || (id a) (binary && (id b) (id c)))",
             "&& binds tighter than ||");
    check_eq(dump_expr("a === b && c < d"),
             "(binary && (binary === (id a) (id b)) (binary < (id c) (id d)))",
             "equality and relational levels");
    check_eq(dump_expr("a < b + c"), "(binary < (id a) (binary + (id b) (id c)))",
             "additive binds tighter than relational");
    check_eq(dump_expr("(a + b) * c"), "(binary * (binary + (id a) (id b)) (id c))",
             "parentheses override precedence");
    check_eq(dump_expr("a % 2 !== 0"), "(binary !== (binary % (id a) (num 2)) (num 0))",
             "modulo then inequality");
}

void test_unary_conditional_member_call() {
    check_eq(dump_expr("!a"), "(unary ! (id a))", "not");
    check_eq(dump_expr("- -a"), "(unary - (unary - (id a)))", "nested unary");
    check_eq(dump_expr("-a * b"), "(binary * (unary - (id a)) (id b))", "unary binds tighter");
    check_eq(dump_expr("a ? b : c ? d : e"), "(cond (id a) (id b) (cond (id c) (id d) (id e)))",
             "conditional nests to the right");
    check_eq(dump_expr("a || b ? c : d"), "(cond (binary || (id a) (id b)) (id c) (id d))",
             "test is a full || expression");
    check_eq(dump_expr("a.b.c"), "(member c (member b (id a)))", "member chain");
    check_eq(dump_expr("f(1, x)"), "(call (id f) (num 1) (id x))", "call");
    check_eq(dump_expr("f()"), "(call (id f))", "empty call");
    check_eq(dump_expr("f(a,)"), "(call (id f) (id a))", "trailing comma in a call");
    check_eq(dump_expr("a.b(c).d"), "(member d (call (member b (id a)) (id c)))",
             "call then member");
    check_eq(dump_expr("row.type"), "(member type (id row))", "a keyword is a valid member name");
}

void test_literals() {
    check_eq(dump_expr("42"), "(num 42)", "number");
    check_eq(dump_expr("\"a\\nb\""), "(str \"a\\nb\")", "string with escape");
    check_eq(dump_expr("true"), "(true)", "true");
    check_eq(dump_expr("false"), "(false)", "false");
    check_eq(dump_expr("null"), "(null)", "null");
    check_eq(dump_expr("`plain`"), "(template \"plain\")", "template without substitutions");
    check_eq(dump_expr("`a${x}b${y + 1}c`"),
             "(template \"a\" (id x) \"b\" (binary + (id y) (num 1)) \"c\")",
             "template with substitutions");
    check_eq(dump_expr("`${`in${x}`}`"), "(template \"\" (template \"in\" (id x) \"\") \"\")",
             "nested templates");
    check_eq(dump_expr("[1, a, \"s\"]"), "(array (num 1) (id a) (str \"s\"))", "array");
    check_eq(dump_expr("[]"), "(array)", "empty array");
    check_eq(dump_expr("{ a: 1, \"b-c\": x, d }"),
             "(object (a (num 1)) (\"b-c\" (id x)) (d (id d)))",
             "object literal with string key and shorthand");
    check_eq(dump_expr("{ type: 1 }"), "(object (type (num 1)))", "keyword key");
}

void test_arrow_functions() {
    check_eq(dump_expr("x => x + 1"), "(arrow (x) (binary + (id x) (num 1)))", "single parameter");
    check_eq(dump_expr("(a, b) => a"), "(arrow (a b) (id a))", "two parameters");
    check_eq(dump_expr("() => setCount(count + 1)"),
             "(arrow () (call (id setCount) (binary + (id count) (num 1))))", "no parameters");
    check_eq(dump_expr("() => { setA(1); setB(2); }"),
             "(arrow () (block (call (id setA) (num 1)) (call (id setB) (num 2))))",
             "block body of calls");
    check_eq(dump_expr("() => {}"), "(arrow () (block))", "empty block");
    check_eq(dump_expr("() => { a(); return () => { b(); }; }"),
             "(arrow () (block (call (id a)) (return (arrow () (block (call (id b)))))))",
             "return of a function in a block body (effect cleanup form)");
    check_eq(dump_expr("() => { return; }"), "(arrow () (block (return)))", "bare return");
    check_eq(dump_expr("(a)"), "(id a)", "a parenthesized identifier is not an arrow");
    check_eq(dump_expr("(a) * 2"), "(binary * (id a) (num 2))", "paren then operator");
    check_eq(dump_expr("(row, i) => (row.id)"), "(arrow (row i) (member id (id row)))",
             "parenthesized body");
    check_eq(dump_expr("(a,)=> a"), "(arrow (a) (id a))", "trailing comma in parameters");

    const auto bad = parse_expression("(a, b)");
    check(bad.root == nullptr, "a parenthesized list is not an expression");
    check_eq(codes(bad), "TESSERA_JSX_PARSE_UNEXPECTED_TOKEN;", "reported once");
}

void test_typed_arrow_functions() {
    check_eq(dump_expr("(values: FormValues): void => { go(values); }"),
             "(arrow (values:FormValues) -> void (block (call (id go) (id values))))",
             "native handler signature (spec 9.3)");
    check_eq(dump_expr("(a: int, b: string) => a"), "(arrow (a:int b:string) (id a))",
             "typed parameters without a return type");
    check_eq(dump_expr("(a: int, b) => a"), "(arrow (a:int b) (id a))",
             "typed and untyped parameters mix");
    check_eq(dump_expr("(): int => 1"), "(arrow () -> int (num 1))", "return type only");
    check_eq(dump_expr("(e: { id: int } | null): void => go()"),
             "(arrow (e:{id:int}|null) -> void (call (id go)))", "structured parameter type");
    check_eq(dump_expr("c ? (a) : b => d"), "(cond (id c) (id a) (arrow (b) (id d)))",
             "the colon of a conditional is not a return type");
    check_eq(dump_expr("(a): => 1"), "<null>",
             "a missing return type is a syntax error, not an arrow");
    check_eq(dump_expr("c ? (a) : (b) : d"), "<null>", "still an error, not an arrow");
    check_eq(codes(parse_expression("(a: any) => a")), "TESSERA_JSX_TYPE_ANY;",
             "parameter types are checked like any type");
    check_eq(codes(parse_expression("(a: number) => a")), "TESSERA_JSX_TYPE_NUMBER;",
             "bare number in a handler parameter");
    check_eq(codes(parse_expression("(a: ) => a")), "TESSERA_JSX_PARSE_UNEXPECTED_TOKEN;",
             "a failed attempt leaves one diagnostic");
}

void test_hook_calls_with_type_arguments() {
    check_eq(dump_expr("useState<int>(0)"), "(call (id useState) <int> (num 0))",
             "type argument on a hook call");
    check_eq(dump_expr("useRef<Text>(null)"), "(call (id useRef) <Text> (null))", "ref");
    check_eq(dump_expr("useState<Array<int>>(x)"), "(call (id useState) <Array<int>> (id x))",
             "`>>` closes two argument lists");
    check_eq(dump_expr("useState<{ a: int } | null>(null)"),
             "(call (id useState) <{a:int}|null> (null))", "object and union arguments");
    check_eq(dump_expr("useX < 3"), "(binary < (id useX) (num 3))",
             "a comparison is not a type argument list");
    check_eq(dump_expr("useX < y > z"), "(binary > (binary < (id useX) (id y)) (id z))",
             "type arguments only count when a call follows");
    check_eq(dump_expr("useX < y > (z)"), "(call (id useX) <y> (id z))",
             "ambiguous input is read as TypeScript reads it");
    check_eq(dump_expr("foo<int>(1)"), "(binary > (binary < (id foo) (id int)) (num 1))",
             "only use* names take type arguments");
    check_eq(codes(parse_expression("useState<number>(0)")), "TESSERA_JSX_TYPE_NUMBER;",
             "bare number in a type argument");
}

void test_speculation_leaves_no_diagnostics_behind() {
    // The arrow-parameter attempt lexes `#` and reports it; the real parse stops at `,` first, so
    // the attempt's diagnostic must have been rewound.
    const auto result = parse_expression("(a, # b)");
    check_eq(codes(result), "TESSERA_JSX_PARSE_UNEXPECTED_TOKEN;",
             "diagnostics from the abandoned attempt are dropped");
}

void test_subset_rejections_keep_parsing() {
    struct Case {
        const char* source;
        const char* code;
    };
    const Case cases[] = {
        {"a == b", "TESSERA_JSX_SUBSET_LOOSE_EQUALITY;"},
        {"a != b", "TESSERA_JSX_SUBSET_LOOSE_EQUALITY;"},
        // ADR-066 item 1 accepts `??` and `?.` as expressions, so they are no longer operator
        // rejections; the remaining rejected operators keep their code.
        {"a ** b", "TESSERA_JSX_SUBSET_OPERATOR;"},
        {"a & b", "TESSERA_JSX_SUBSET_OPERATOR;"},
        {"a << b", "TESSERA_JSX_SUBSET_OPERATOR;"},
        {"~a", "TESSERA_JSX_SUBSET_OPERATOR;"},
        {"typeof a", "TESSERA_TIER_DYNAMIC_TYPEOF;"},
        {"a instanceof b", "TESSERA_JSX_SUBSET_OPERATOR;"},
        {"i++", "TESSERA_JSX_SUBSET_MUTATION;"},
        {"--i", "TESSERA_JSX_SUBSET_MUTATION;"},
        {"x = 1", "TESSERA_JSX_SUBSET_MUTATION;"},
        {"x += 1", "TESSERA_JSX_SUBSET_MUTATION;"},
        {"a[1.5]", "TESSERA_JSX_SUBSET_MEMBER;"},
        {"await x", "TESSERA_JSX_SUBSET_ASYNC;"},
    };
    for (const auto& test : cases) {
        const auto result = parse_expression(test.source);
        check_eq(codes(result), test.code, std::string("rejection of ") + test.source);
        check(result.root != nullptr, std::string("tree kept for ") + test.source);
        check(!result.ok(), std::string("not ok: ") + test.source);
    }
    check_eq(dump_expr("a == b"), "(binary == (id a) (id b))", "operator spelling is preserved");
    check_eq(codes(parse_expression("key in map")), "", "`in` is accepted for maps");
    for (const char* nullish : {"a == null", "a != null", "undefined != a", "a == undefined"}) {
        check_eq(codes(parse_expression(nullish)), "",
                 std::string("a null test is accepted: ") + nullish);
    }

    const auto two = parse_expression("a == b != c");
    check_eq(codes(two), "TESSERA_JSX_SUBSET_LOOSE_EQUALITY;TESSERA_JSX_SUBSET_LOOSE_EQUALITY;",
             "every independent error is reported");
}

void test_rejected_keywords_are_fatal_and_specific() {
    struct Case {
        const char* source;
        const char* code;
    };
    const Case cases[] = {
        {"class A {}", "TESSERA_JSX_SUBSET_CLASS;"},
        {"new X()", "TESSERA_JSX_SUBSET_CLASS;"},
        {"this", "TESSERA_JSX_SUBSET_CLASS;"},
        {"let x", "TESSERA_JSX_SUBSET_MUTATION;"},
        {"if (a) {}", "TESSERA_JSX_SUBSET_STATEMENT;"},
        {"return 1", "TESSERA_JSX_SUBSET_STATEMENT;"},
        {"async () => 1", "TESSERA_JSX_SUBSET_ASYNC;"},
        {"function () {}", "TESSERA_JSX_SUBSET_FUNCTION_VALUE;"},
        {"import x", "TESSERA_JSX_SUBSET_IMPORT;"},
        // ADR-066 item 3 accepts `{ ...record, field: value }`, so a spread is no longer a literal
        // rejection. A spread that is not the first entry still is.
        {"{ a: 1, ...b }", "TESSERA_JSX_SUBSET_LITERAL;"},
    };
    for (const auto& test : cases) {
        const auto result = parse_expression(test.source);
        check_eq(codes(result), test.code, std::string("keyword rejection of ") + test.source);
        check(result.root == nullptr, std::string("no tree for ") + test.source);
    }
}

void test_syntax_errors() {
    check_eq(codes(parse_expression("")), "TESSERA_JSX_PARSE_UNEXPECTED_TOKEN;", "empty input");
    check_eq(codes(parse_expression("a +")), "TESSERA_JSX_PARSE_UNEXPECTED_TOKEN;", "dangling +");
    check_eq(codes(parse_expression("a b")), "TESSERA_JSX_PARSE_UNEXPECTED_TOKEN;",
             "two expressions");
    check_eq(codes(parse_expression("f(1")), "TESSERA_JSX_PARSE_UNEXPECTED_TOKEN;", "open call");
    check_eq(codes(parse_expression("a ? b")), "TESSERA_JSX_PARSE_UNEXPECTED_TOKEN;",
             "conditional without else");
    check_eq(codes(parse_expression("a.")), "TESSERA_JSX_PARSE_UNEXPECTED_TOKEN;", "member name");
    check_eq(codes(parse_expression("`a${x")), "TESSERA_JSX_PARSE_UNEXPECTED_TOKEN;",
             "substitution without a closing brace");
    check_eq(codes(parse_expression("`a${x}b")), "TESSERA_JSX_LEX_UNTERMINATED_TEMPLATE;",
             "unterminated template tail is a lexer diagnostic");

    const auto result = parse_expression("a +\n  )");
    check(result.diagnostics.size() == 1, "one diagnostic");
    check_eq(format_diagnostic(first_diag(result)),
             "2:3: error[TESSERA_JSX_PARSE_UNEXPECTED_TOKEN]: unexpected `)`, expected an "
             "expression",
             "diagnostic text and location");
}

void test_diagnostic_text_golden() {
    const auto result = parse_expression("a == b");
    check_eq(format_diagnostic(first_diag(result)),
             "1:3: error[TESSERA_JSX_SUBSET_LOOSE_EQUALITY]: loose equality is not supported\n"
             "  help: use `===`",
             "loose equality text");
}

// Issue #1884: a `/pattern/` literal is a primary expression, distinguished from division by
// position; `.test` is the only accepted use and the lexer validates the pattern syntax.
void test_regex_literal() {
    const auto result = parse_expression("/^[\\w.-]+:\\d{1,5}$/.test(value)");
    check(result.ok(), "a regex test expression parses");
    if (result.root) {
        check(result.root->kind == ExprKind::Call, "the literal is the receiver of a call");
        const Expr& callee = *result.root->operands[0];
        check(callee.kind == ExprKind::Member && callee.text == "test", "the method is `.test`");
        check(callee.operands[0]->kind == ExprKind::Regex, "the receiver is a regex literal");
        check_eq(callee.operands[0]->text, "^[\\w.-]+:\\d{1,5}$", "the pattern text is kept raw");
        check(result.root->span.offset == 0, "the expression starts at the literal");
    }
    check_eq(dump_expr("/a\\/b/.test(s)"), "(call (member test (regex \"a\\\\/b\")) (id s))",
             "an escaped slash stays in the pattern");
    check_eq(dump_expr("a / b"), "(binary / (id a) (id b))", "division is still a binary operator");
    check_eq(codes(parse_expression("/a/gg")), "TESSERA_JSX_LEX_INVALID_REGEX;",
             "flags are rejected");
    check_eq(codes(parse_expression("/(a/")), "TESSERA_JSX_LEX_INVALID_REGEX;",
             "an unsupported pattern is rejected");
    check_eq(codes(parse_expression("/a")), "TESSERA_JSX_LEX_INVALID_REGEX;",
             "an unterminated literal is rejected");
}

void test_node_spans_slice_the_source() {
    const std::string source = "(a + b) * c(d, \"s\")";
    const auto result = parse_expression(source);
    check(result.ok(), "parses");
    if (!result.root) {
        return;
    }
    const SourceMap map(source);
    const Expr& root = *result.root;
    check_eq(std::string(map.slice(root.span)), source, "root covers the whole expression");
    check_eq(std::string(map.slice(root.operands[0]->span)), "(a + b)",
             "a parenthesized node covers its parentheses");
    check_eq(std::string(map.slice(root.operands[1]->span)), "c(d, \"s\")", "call span");
    check_eq(std::string(map.slice(root.operands[1]->operands[2]->span)), "\"s\"", "string span");
}

void test_comments_are_returned() {
    const auto result = parse_expression("a /* one */ + // two\n b");
    check(result.ok(), "comments are trivia");
    check(result.comments.size() == 2, "both comments kept");
    check_eq(std::string(result.comments[1].text), " two", "line comment text");
}

} // namespace

int main() {
    test_precedence_and_associativity();
    test_unary_conditional_member_call();
    test_literals();
    test_arrow_functions();
    test_typed_arrow_functions();
    test_hook_calls_with_type_arguments();
    test_speculation_leaves_no_diagnostics_behind();
    test_subset_rejections_keep_parsing();
    test_rejected_keywords_are_fatal_and_specific();
    test_syntax_errors();
    test_diagnostic_text_golden();
    test_regex_literal();
    test_node_spans_slice_the_source();
    test_comments_are_returned();
    return finish("jsx expression tests");
}
