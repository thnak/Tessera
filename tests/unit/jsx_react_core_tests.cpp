// SPDX-License-Identifier: MIT

// ADR-066 item 1: the cheap acceptances. Split from jsx_module_tests.cpp when that file reached the
// 500-line hard limit; the subject is the React spellings a port uses, not the module grammar.

#include "jsx_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace jsx_test;
using namespace tessera::compiler::jsx;

// ADR-066 item 1: the cheap acceptances. Each case is the spelling a ported React file uses, and
// the check is that it parses as the item it should be rather than as an error.
void test_react_core_acceptances() {
    // `import React from "react"` and `import * as React from "react"`: accepted and ignored,
    // because the automatic JSX runtime means the binding is never read.
    const auto default_import = parse_module("import React from \"react\";");
    check_eq(codes(default_import), "", "`import React from \"react\"` is accepted");
    if (default_import.root && default_import.root->items.size() == 1) {
        check(default_import.root->items[0].ignored_react_import,
              "the React default import is marked ignored");
    } else {
        check(false, "one item for the React default import");
    }
    const auto namespace_import = parse_module("import * as React from \"react\";");
    check_eq(codes(namespace_import), "", "`import * as React from \"react\"` is accepted");
    if (namespace_import.root && namespace_import.root->items.size() == 1) {
        check(namespace_import.root->items[0].ignored_react_import,
              "the React namespace import is marked ignored");
    } else {
        check(false, "one item for the React namespace import");
    }
    // Any other default or namespace import stays the rejection it was.
    check_eq(codes(parse_module("import React from \"./React\";")), "TESSERA_JSX_SUBSET_IMPORT;",
             "a non-React default import is still rejected");
    check_eq(codes(parse_module("import * as R from \"react\";")), "TESSERA_JSX_SUBSET_IMPORT;",
             "a differently named namespace import is still rejected");

    // `export default function Name(...)`: the component is declared under its own name.
    const auto default_export = parse_module("export default function Page() { return <div />; }");
    check_eq(codes(default_export), "", "`export default function` is accepted");
    if (default_export.root && default_export.root->items.size() == 1) {
        const auto& item = default_export.root->items[0];
        check(item.kind == ItemKind::Component, "the default export is a component");
        check(item.default_export, "the item records that it was the default export");
        check_eq(item.name, "Page", "the component keeps its declared name");
    } else {
        check(false, "one item for the default-exported component");
    }

    // Arrow-function components, in both body spellings.
    const auto arrow_block =
        parse_module("export const Avatar = ({ initials }: { initials: string }) => {\n"
                     "  return <div>{initials}</div>;\n"
                     "};");
    check_eq(codes(arrow_block), "", "an arrow component with a block body is accepted");
    if (arrow_block.root && arrow_block.root->items.size() == 1) {
        const auto& item = arrow_block.root->items[0];
        check(item.kind == ItemKind::Component, "the arrow is a component");
        check_eq(item.name, "Avatar", "the arrow component keeps its name");
        check(item.returned != nullptr, "the arrow component has a returned element");
        check(item.has_props && item.props_destructured,
              "the arrow component has destructured props");
    } else {
        check(false, "one item for the arrow component");
    }
    const auto arrow_expr = parse_module("const Badge = () => <span />;");
    check_eq(codes(arrow_expr), "", "an arrow component with an expression body is accepted");
    if (arrow_expr.root && arrow_expr.root->items.size() == 1) {
        check(arrow_expr.root->items[0].kind == ItemKind::Component,
              "the expression-bodied arrow is a component");
        check(arrow_expr.root->items[0].returned != nullptr,
              "the expression-bodied arrow has a returned element");
    } else {
        check(false, "one item for the expression-bodied arrow");
    }

    // The usual spelling wraps the expression body in parentheses, and the props may be named by
    // `React.FC` on the constant or follow a return type.
    for (const char* source : {"type P = { label: string };\n"
                               "const A = ({ label }: P) => (\n  <p>{label}</p>\n);",
                               "type P = { label: string };\n"
                               "const A = (props: P) => (<p>{props.label}</p>);",
                               "type P = { label: string };\n"
                               "const A: React.FC<P> = ({ label }) => (<p>{label}</p>);",
                               "type P = { label: string };\n"
                               "const A: FC<P> = (props) => {\n  return <p>{props.label}</p>;\n};",
                               "type P = { label: string };\n"
                               "const A = ({ label }: P): JSX.Element => <p>{label}</p>;"}) {
        const auto wrapped = parse_module(source);
        check_eq(codes(wrapped), "", source);
        const bool component = wrapped.root && wrapped.root->items.size() == 2 &&
                               wrapped.root->items[1].kind == ItemKind::Component;
        check(component, source);
        if (component) {
            const auto& item = wrapped.root->items[1];
            check(item.returned != nullptr && item.props_type != nullptr, source);
            check(item.props_type && item.props_type->text == "P", source);
        }
    }
    // An arrow that chooses between elements is a component too.
    for (const char* source :
         {"const A = (p: P) => (p.on ? <p>a</p> : <p>b</p>);",
          "const A = (p: P) => (p.on && <p>a</p>);",
          "const A = (p: P) => { if (p.on) { return <p>a</p>; } return <p>b</p>; };"}) {
        check_eq(codes(parse_module(source)), "", source);
    }
    // An uppercase arrow that yields markup is a component written wrongly, never a silent
    // constant.
    for (const char* source :
         {"const A = (p: P) => p.on ? <p>a</p> : <p>b</p>;", // a choice needs parentheses
          "const A = (p: P) => p.rows.map((row) => <p>{row}</p>);", "const A = (p) => <p>a</p>;",
          "const A = p => <p>a</p>;"}) {
        const auto rejected = parse_module(source);
        check(!codes(rejected).empty(), source);
    }
    const auto plain = parse_module("const Pick = (on: bool) => on ? 1 : 2;");
    check_eq(codes(plain), "", "an uppercase arrow that yields no markup stays a constant");

    // `as const` only narrows a type, so it is dropped wherever it is written.
    check_eq(codes(parse_module("function useT(on: bool) {\n  return [on, on] as const;\n}")), "",
             "`as const` on a hook's return is accepted");

    // `memo` around an inline component is the component itself, in each spelling.
    for (const char* source :
         {"type P = { label: string };\n"
          "const A = memo(function Row({ label }: P) {\n  return <p>{label}</p>;\n});",
          "type P = { label: string };\nconst A = memo(({ label }: P) => <p>{label}</p>);",
          "type P = { label: string };\nconst A = memo((props: P) => (<p>{props.label}</p>));",
          "type P = { label: string };\n"
          "const A = memo((props: P) => {\n  return <p>{props.label}</p>;\n});"}) {
        const auto memoized = parse_module(source);
        check_eq(codes(memoized), "", source);
        check(memoized.root && memoized.root->items.size() == 2 &&
                  memoized.root->items[1].kind == ItemKind::Component &&
                  memoized.root->items[1].name == "A",
              source);
    }

    // A `function` declaration in a component body is the `const` arrow it is equivalent to.
    const auto declared = parse_module("function A() {\n"
                                       "  const [n, setN] = useState(0);\n"
                                       "  function up(): void {\n"
                                       "    setN(n + 1);\n"
                                       "  }\n"
                                       "  return <button onClick={up}>{n}</button>;\n"
                                       "}");
    check_eq(codes(declared), "", "a local function declaration is accepted");
    check(declared.root && declared.root->items.size() == 1 &&
              declared.root->items[0].body.size() == 2 &&
              declared.root->items[0].body[1].names == std::vector<std::string>{"up"} &&
              declared.root->items[0].body[1].init != nullptr &&
              declared.root->items[0].body[1].init->kind == ExprKind::Arrow,
          "it is a constant bound to an arrow");

    // A parenthesized value that is not JSX stays a constant, and keeps its annotation.
    const auto value = parse_module("const Total: int = (1 + 2);");
    check_eq(codes(value), "", "a parenthesized constant is accepted");
    check(value.root && value.root->items.size() == 1 &&
              value.root->items[0].kind == ItemKind::Const && value.root->items[0].type != nullptr,
          "the constant keeps its type annotation");

    // A lowercase `const` arrow is an ordinary constant, not a component: the attempt is rewound
    // and the text parses as the constant it is.
    const auto helper = parse_module("const format = (v: string) => v;");
    check_eq(codes(helper), "", "a lowercase arrow constant is accepted");
    if (helper.root && helper.root->items.size() == 1) {
        check(helper.root->items[0].kind == ItemKind::Const,
              "a lowercase arrow stays a constant, not a component");
        check(helper.root->items[0].init != nullptr, "the constant keeps its initializer");
    } else {
        check(false, "one item for the lowercase arrow constant");
    }
    // An uppercase `const` that is not a component is still a constant.
    const auto not_a_component = parse_module("const LIMIT = 10;");
    check_eq(codes(not_a_component), "", "an uppercase constant is accepted");
    if (not_a_component.root && not_a_component.root->items.size() == 1) {
        check(not_a_component.root->items[0].kind == ItemKind::Const,
              "an uppercase constant stays a constant");
    } else {
        check(false, "one item for the uppercase constant");
    }

    // `useMemo` and `useCallback`, safe forms: the wrapped value becomes the initializer.
    const auto memo = parse_module("function A({ rows }: { rows: string[] }) {\n"
                                   "  const n = useMemo(() => rows.length, [rows]);\n"
                                   "  return <div>{n}</div>;\n"
                                   "}");
    check_eq(codes(memo), "", "the safe `useMemo` form is accepted");
    if (memo.root && memo.root->items.size() == 1 && !memo.root->items[0].body.empty()) {
        const auto& statement = memo.root->items[0].body[0];
        check(statement.init != nullptr, "the memo statement has an initializer");
        if (statement.init) {
            check(statement.init->kind != ExprKind::Call,
                  "the memo call is desugared away, leaving the wrapped expression");
        }
    } else {
        check(false, "one statement for the memo");
    }
    const auto callback = parse_module("function A() {\n"
                                       "  const [on, setOn] = useState<boolean>(false);\n"
                                       "  const toggle = useCallback(() => setOn(!on), [on]);\n"
                                       "  return <div onClick={toggle} />;\n"
                                       "}");
    check_eq(codes(callback), "", "the safe `useCallback` form is accepted");
    if (callback.root && callback.root->items.size() == 1 &&
        callback.root->items[0].body.size() > 1) {
        const auto& statement = callback.root->items[0].body[1];
        check(statement.init != nullptr && statement.init->kind == ExprKind::Arrow,
              "the callback call is desugared to the arrow it wraps");
    } else {
        check(false, "two statements for the callback");
    }
    // A form outside the safe shapes is left alone, so the rules report it (a block body of
    // `const` locals and one `return` is a safe shape since ADR-111, see jsx_block_memo_tests).
    const auto unsafe_memo =
        parse_module("function A() { const v = useMemo(() => { for (const x of "
                     "[1]) { return x; } return 2; }, []); "
                     "return <div>{v}</div>; }");
    check_eq(codes(unsafe_memo), "", "an unsafe `useMemo` still parses");
    if (unsafe_memo.root && unsafe_memo.root->items.size() == 1 &&
        !unsafe_memo.root->items[0].body.empty()) {
        const auto& statement = unsafe_memo.root->items[0].body[0];
        check(statement.init != nullptr && statement.init->kind == ExprKind::Call,
              "an unsafe `useMemo` keeps its call, so the rules can reject it");
    } else {
        check(false, "one statement for the unsafe memo");
    }

    // `??` and `?.` are expressions now, not operator rejections.
    check_eq(codes(parse_module("function A({ a, b }: { a?: string; b: string }) {"
                                " return <div>{a ?? b}</div>; }")),
             "", "`??` is accepted");
    check_eq(codes(parse_module("function A({ a }: { a?: string }) {"
                                " return <div>{a?.length}</div>; }")),
             "", "`?.` is accepted");
    // The other rejected operators keep their codes.
    check_eq(codes(parse_module("function A({ a }: { a: int }) { return <div>{a ** 2}</div>; }")),
             "TESSERA_JSX_SUBSET_OPERATOR;", "`**` is still rejected");
}

// Issue #1884 Layer 1: TypeScript 4.5 inline `type` import specifiers. A type-only specifier marks
// the name, and a list where every specifier is type-only is the same type-only edge as
// `import type { ... }`.
void test_inline_type_imports() {
    const auto mixed = parse_module("import { useId, type ReactNode } from \"react\";");
    check_eq(codes(mixed), "", "a mixed value/type import parses");
    if (mixed.root && mixed.root->items.size() == 1) {
        const auto& item = mixed.root->items[0];
        check(item.kind == ItemKind::Import, "the item is an import");
        check(!item.type_only, "a mixed import keeps its runtime edge");
        check(item.names.size() == 2, "both specifiers are kept");
        if (item.names.size() == 2) {
            check_eq(item.names[0].name, "useId", "the value specifier name");
            check(!item.names[0].type_only, "the value specifier is not type-only");
            check_eq(item.names[1].name, "ReactNode", "the type specifier name");
            check(item.names[1].type_only, "the inline `type` specifier is type-only");
        }
    } else {
        check(false, "one item for the mixed import");
    }
    check_eq(dump_module("import { useId, type ReactNode } from \"react\";"),
             "(module\n  (import \"react\" useId type ReactNode))", "the mixed import dump");

    // Renamed inline type specifier.
    const auto renamed = parse_module("import { type CSSProperties as Style } from \"react\";");
    check_eq(codes(renamed), "", "a renamed inline type import parses");
    if (renamed.root && renamed.root->items.size() == 1 &&
        renamed.root->items[0].names.size() == 1) {
        const auto& item = renamed.root->items[0];
        check(item.type_only, "all-type-only list is a type-only import");
        check(item.names[0].type_only, "the specifier keeps its type-only flag");
        check_eq(std::string(item.names[0].local()), "Style", "the local alias is bound");
    } else {
        check(false, "one renamed specifier");
    }

    // Every specifier marked `type` adds no runtime import edge, same as `import type { ... }`.
    const auto all_type = parse_module("import { type A, type B } from \"./types\";");
    check_eq(codes(all_type), "", "an all-type inline import parses");
    check(all_type.root && all_type.root->items[0].type_only,
          "an all-type inline import is marked type-only");
    check_eq(dump_module("import { type A, type B } from \"./types\";"),
             dump_module("import type { A, B } from \"./types\";"),
             "an all-type inline import dumps like `import type`");

    // `type` still cannot be imported as a value name, and a bare trailing modifier is a syntax
    // error pointing at the missing name.
    check_eq(codes(parse_module("import { type } from \"./x\";")),
             "TESSERA_JSX_PARSE_UNEXPECTED_TOKEN;", "`type` needs a name after it");
    check_eq(codes(parse_module("import { type A, } from \"./x\";")), "",
             "a trailing comma after an inline type specifier is accepted");
}

// Issue #1884 Layer 2: `type` is a contextual identifier, so a prop named `type` (HTML button and
// input) can be destructured with a default and read as a value.
void test_type_as_contextual_identifier() {
    const auto props = parse_module("type Props = { type?: string; label: string };\n"
                                    "function Button({ type = \"button\", label }: Props) {\n"
                                    "  return <Text>{type}{label}</Text>;\n"
                                    "}");
    check_eq(codes(props), "", "a destructured prop named `type` with a default parses");
    if (props.root && props.root->items.size() == 2) {
        const auto& component = props.root->items[1];
        check_eq(validity_text(props), "VV", "both items are valid");
        check(component.props_bindings.size() == 2, "both props bindings are kept");
        if (component.props_bindings.size() == 2) {
            check_eq(component.props_bindings[0].name, "type", "the first binding is `type`");
            check(component.props_bindings[0].default_value != nullptr, "`type` keeps its default");
        }
        check(component.returned != nullptr && component.returned->children.size() >= 1,
              "the returned element is parsed");
    } else {
        check(false, "two items for the `type` prop module");
    }
    // A `type` attribute and a `type` expression both use the same contextual name.
    const auto attr = parse_module("function Button({ type }: { type: string }) {\n"
                                   "  return <button type={type}>ok</button>;\n"
                                   "}");
    check_eq(codes(attr), "", "a JSX `type` attribute and its `type` expression parse");
    // `type` used as a local name and in an expression.
    check_eq(
        codes(parse_module("function A() { const type = \"x\"; return <Text>{type}</Text>; }")), "",
        "a `const type` local parses");
    check_eq(codes(parse_module("function A() { return <Text>{type}</Text>; }")), "",
             "a bare `type` reference parses");
}

// Issue #1884: `as T` assertions (Meter's `... as CSSProperties`, App's `... as readonly string[]`
// and `id as Screen`) are type-level and dropped; the IR sees the asserted expression unchanged.
void test_as_type_assertions() {
    check_eq(dump_expr("value as CSSProperties"), dump_expr("value"),
             "an assertion lowers to the asserted expression");
    check_eq(codes(parse_expression("({ \"--level\": 1 }) as CSSProperties")), "",
             "an object literal style assertion parses");
    check_eq(codes(parse_expression("(screens as readonly string[]).includes(id)")), "",
             "a readonly array assertion over a call parses");
    check_eq(codes(parse_module("function A({ id }: { id: string }) {\n"
                                "  setRange(id as RangeId);\n"
                                "  return <View />;\n"
                                "}")),
             "", "a cast call argument parses");
    check_eq(dump_expr("items as const"), dump_expr("items"),
             "`as const` only narrows a type, so it is dropped in an expression too");
}
} // namespace

int main() {
    test_react_core_acceptances();
    test_inline_type_imports();
    test_type_as_contextual_identifier();
    test_as_type_assertions();
    return finish("jsx react core acceptance tests");
}