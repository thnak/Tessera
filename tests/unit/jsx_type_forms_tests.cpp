// SPDX-License-Identifier: MIT
//
// ADR-058 typing rule 1 (#547): the type and declaration forms a port writes that the subset
// absorbs at compile time - `interface`, `Partial`/`Required`/`Pick`/`Omit`, record intersections,
// string `enum` and `as const` objects. Each is checked as "parses to the same module as the form
// it stands for", and each rejection carries its stable code.

#include "jsx_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace jsx_test;
using namespace tessera::compiler::jsx;

void test_forms() {
    // ADR-058 typing rule 1 (#547): an interface is the same module item as the alias it replaces.
    check_eq(dump_module("export interface Props { initial: int; label?: string }"),
             dump_module("export type Props = { initial: int; label?: string };"),
             "an interface parses to the type alias of the same members");
    check(parse_module("export interface P { a: int }").root->items[0].exported,
          "an exported interface keeps the flag");
    // #547: the utility types and record intersections expand to the one object type.
    check_eq(dump_module("type P = { a: int; b?: string };\ntype X = Partial<P>;"),
             dump_module("type P = { a: int; b?: string };\ntype X = { a?: int; b?: string };"),
             "Partial makes every member optional");
    check_eq(dump_module("type P = { a?: int; b: string };\ntype X = Required<P>;"),
             dump_module("type P = { a?: int; b: string };\ntype X = { a: int; b: string };"),
             "Required drops the optional marks");
    check_eq(
        dump_module("type P = { a: int; b: string; c: bool };\ntype X = Pick<P, \"a\" | \"c\">;"),
        dump_module("type P = { a: int; b: string; c: bool };\ntype X = { a: int; c: bool };"),
        "Pick keeps the named members");
    check_eq(dump_module("type P = { a: int; b: string };\ntype X = Omit<P, \"b\">;"),
             dump_module("type P = { a: int; b: string };\ntype X = { a: int };"),
             "Omit drops the named members");
    check_eq(dump_module("type X = A & B;\ntype A = { a: int };\ntype B = { b: string };"),
             dump_module(
                 "type X = { a: int; b: string };\ntype A = { a: int };\ntype B = { b: string };"),
             "an intersection of records expands, whatever the declaration order");
    check_eq(
        dump_module("interface A { a: int }\ninterface B { b: int }\ntype X = Partial<A & B>;"),
        dump_module(
            "interface A { a: int }\ninterface B { b: int }\ntype X = { a?: int; b?: int };"),
        "utility types compose with intersections");
    check_eq(codes(parse_module("type X = Partial<Imported>;")), "TESSERA_JSX_TYPE_UTILITY;",
             "a utility type over a name not declared here is rejected with the fix");
    check_eq(codes(parse_module("type A = { a: int };\ntype X = Omit<A, \"zz\">;")),
             "TESSERA_JSX_TYPE_UTILITY;", "an unknown key is rejected");
    check_eq(codes(parse_module("type A = { a: int };\ntype X = A & int;")),
             "TESSERA_JSX_TYPE_INTERSECTION;", "only records intersect");
    check_eq(codes(parse_module("interface P extends Q { a: int }")), "TESSERA_JSX_SUBSET_TYPES;",
             "interface extends is rejected with the fix");
    check_eq(codes(parse_module("interface P<T> { a: T }")), "TESSERA_JSX_SUBSET_TYPES;",
             "a generic interface is rejected");
    // A string enum is the union of its values, and `Color.Red` is the literal.
    check_eq(dump_module("enum Color { Red = \"red\", Blue = \"blue\" }\nconst k = Color.Blue;"),
             dump_module("type Color = \"red\" | \"blue\";\nconst k = \"blue\";"),
             "a string enum lowers to a literal union and its members to literals");
    check_eq(dump_module("export enum Size { S = \"s\", }"),
             dump_module("export type Size = \"s\";"),
             "an exported one-member enum with a trailing comma");
    check_eq(dump_module("const T = { dark: \"d\", light: \"l\" } as const;\nconst x = T.light;"),
             dump_module("const T = { dark: \"d\", light: \"l\" };\nconst x = \"l\";"),
             "an as const object is a namespace of literals");
    check_eq(codes(parse_module("const COLORS = { dark: \"d\" };")), "",
             "an uppercase constant with an object initializer is not an arrow component");
    check_eq(codes(parse_module("enum E { A = 1 }")), "TESSERA_JSX_TYPE_ENUM;",
             "a numeric enum member is rejected with the fix");
    check_eq(codes(parse_module("enum E { A }")), "TESSERA_JSX_TYPE_ENUM;",
             "an auto-numbered member is rejected");
    check_eq(codes(parse_module("enum E { A = \"a\" }\nconst k = E.B;")), "TESSERA_JSX_TYPE_ENUM;",
             "an unknown member names the known ones");
    check_eq(dump_module("const T = { dark: \"d\", light: \"l\" } as const;\n"
                         "type Theme = typeof T[keyof typeof T];"),
             dump_module("const T = { dark: \"d\", light: \"l\" };\ntype Theme = \"d\" | \"l\";"),
             "typeof NS[keyof typeof NS] is the union of the namespace values");
    check_eq(codes(parse_module("type Theme = typeof T[keyof typeof T];")),
             "TESSERA_JSX_SUBSET_TYPES;",
             "typeof over an undeclared namespace is rejected with the fix");
    check_eq(codes(parse_module("const T = { a: \"a\" } as const;\ntype X = typeof T;")),
             "TESSERA_JSX_SUBSET_TYPES;", "a bare typeof type stays rejected");
    // Issue #1884: `as T` is a type-level assertion, accepted and dropped like `readonly`. A type
    // with no subset spelling still reports its own diagnostic.
    check_eq(codes(parse_module("const a = 1 as int;")), "", "`as int` is accepted and dropped");
    check_eq(codes(parse_module("const a = 1 as any;")), "TESSERA_JSX_TYPE_ANY;",
             "the asserted type is still parsed for subset diagnostics");
    // Issue #1884: the two `typeof` type queries over top-level constants declared earlier.
    check_eq(dump_module("const screens = [\"a\", \"b\"] as const;\n"
                         "type Screen = (typeof screens)[number];"),
             dump_module("const screens = [\"a\", \"b\"];\ntype Screen = \"a\" | \"b\";"),
             "`(typeof X)[number]` is the union of the string-literal array");
    check_eq(dump_module("const presets: Record<string, int> = { \"a\": 1 };\n"
                         "type K = keyof typeof presets;"),
             dump_module("const presets: Record<string, int> = { \"a\": 1 };\ntype K = string;"),
             "`keyof typeof X` over a map constant is string");
    check_eq(dump_module("const T = { a: \"x\", b: \"y\" } as const;\n"
                         "type K = keyof typeof T;"),
             dump_module("const T = { a: \"x\", b: \"y\" };\ntype K = \"a\" | \"b\";"),
             "`keyof typeof X` over a literal object is the union of its keys");
    check_eq(codes(parse_module("type X = (typeof missing)[number];")), "TESSERA_JSX_SUBSET_TYPES;",
             "a missing array constant is rejected with the fix");
    check_eq(codes(parse_module("type X = keyof typeof missing;")), "TESSERA_JSX_SUBSET_TYPES;",
             "a missing map constant is rejected with the fix");
    check_eq(codes(parse_module("const nums = [1, 2] as const;\n"
                                "type X = (typeof nums)[number];")),
             "TESSERA_JSX_SUBSET_TYPES;", "a non-string array constant is rejected");
    // Issue #1884: a string-literal union (or alias to one) is a map key; the key normalizes to
    // `string`, so lowering still sees one `map<string,V>` type.
    check_eq(dump_module("type M = Record<\"a\" | \"b\", int>;"),
             dump_module("type M = Record<string, int>;"),
             "a string-literal union key normalizes to string");
    check_eq(dump_module("type M = Record<Status, string>;\ntype Status = \"on\" | \"off\";"),
             dump_module("type M = Record<string, string>;\ntype Status = \"on\" | \"off\";"),
             "an alias to a string-literal union normalizes, even declared after its use");
    check_eq(codes(parse_module("type Item = { id: string };\ntype M = Record<Item, int>;")),
             "TESSERA_JSX_TYPE_MAP;", "a non-union alias key is still rejected");
    check_eq(codes(parse_module("type M = Record<Missing, int>;")), "TESSERA_JSX_TYPE_MAP;",
             "an unknown key alias is rejected by the expansion");
    check_eq(codes(parse_module("type M = Record<\"a\" | int, int>;")), "TESSERA_JSX_TYPE_MAP;",
             "a mixed union key is rejected");
}

// Issue #1884: generic type aliases and generic components. Applications are substituted into the
// concrete type, so every later pass sees an ordinary object/array/union type; the declaration
// keeps its parameters for dump stability.
void test_generic_type_aliases() {
    check_eq(dump_module("type Box<T> = { value: T };\ntype IntBox = Box<int>;"),
             dump_module("type Box<T> = { value: T };\ntype IntBox = { value: int };"),
             "a generic alias application substitutes its type argument");
    check_eq(dump_module("type Pair<A, B> = { a: A; b: B };\ntype P = Pair<int, string>;"),
             dump_module("type Pair<A, B> = { a: A; b: B };\ntype P = { a: int; b: string };"),
             "two type parameters substitute positionally");
    check_eq(dump_module("type Box<T> = { value: T };\ntype P = { box: Box<string> };"),
             dump_module("type Box<T> = { value: T };\ntype P = { box: { value: string } };"),
             "an application nested in a member expands like any type");
    check_eq(dump_module("type Row = { id: string };\n"
                         "type Column<Row> = { key: keyof Row & string; render?: (row: Row) => "
                         "ReactNode };\n"
                         "type C = Column<{ id: string }>;"),
             dump_module("type Row = { id: string };\n"
                         "type Column<Row> = { key: string; render?: (row: Row) => ReactNode };\n"
                         "type C = { key: string; render?: (row: { id: string }) => ReactNode };"),
             "keyof of a type parameter and an intersection with string normalize to string");
    check_eq(codes(parse_module("type Box<T> = { value: T };\n"
                                "function Card<T>({ value }: Box<T>) { return <View />; }\n")),
             "", "a generic component declaration parses");
    check_eq(codes(parse_module("type Box<T> = { value: T };\n"
                                "function Card<T extends Record<string, int>>({ value }: Box<T>) "
                                "{ return <View />; }\n")),
             "", "the type-parameter constraint parses");
    check_eq(codes(parse_module("type Box<T> = { value: T };\ntype X = Box;")),
             "TESSERA_JSX_SUBSET_TYPES;", "a missing type argument is rejected");
    check_eq(codes(parse_module("type Box<T> = { value: T };\ntype X = Box<int, string>;")),
             "TESSERA_JSX_SUBSET_TYPES;", "too many type arguments are rejected");
    check_eq(codes(parse_module("type Plain = { value: int };\ntype X = Plain<int>;")),
             "TESSERA_JSX_SUBSET_TYPES;", "arguments to a non-generic alias are rejected");
    check_eq(codes(parse_module("type B<T = int> = { value: T };")), "TESSERA_JSX_SUBSET_TYPES;",
             "a default type argument is rejected");
    check_eq(codes(parse_module("type Loop<T> = Loop<T>;\ntype X = Loop<int>;")),
             "TESSERA_JSX_LIMIT_DEPTH;", "a recursive generic alias hits the named depth cap");
    check_eq(codes(parse_module("type Loop<T> = { next?: Loop<T> };\ntype X = Loop<int>;")),
             "TESSERA_JSX_LIMIT_DEPTH;", "a recursive generic through its body hits the cap");
}

// #1034: a namespace is known to the whole file, whatever the order of the declarations.
void test_declared_after_use() {
    check_eq(dump_module("const k = Color.Blue;\nenum Color { Red = \"red\", Blue = \"blue\" }"),
             dump_module("const k = \"blue\";\ntype Color = \"red\" | \"blue\";"),
             "an enum read before its declaration still lowers to the literal");
    check_eq(
        dump_module(
            "type Theme = typeof T[keyof typeof T];\nconst T = { a: \"x\", b: \"y\" } as const;"),
        dump_module("type Theme = \"x\" | \"y\";\nconst T = { a: \"x\", b: \"y\" };"),
        "typeof NS[keyof typeof NS] may come before the object");
    check_eq(codes(parse_module("const k = Color.Blue;\nenum Color { Red = \"red\" }")),
             "TESSERA_JSX_TYPE_ENUM;", "an unknown member of a later enum is still rejected");
    // Seeded from an import: the namespace of another file, keyed by the local name.
    const auto declaring =
        parse_module("export enum Color { Red = \"red\" }\nconst T = { a: \"x\" };");
    check(declaring.root != nullptr && declaring.root->namespaces.size() == 2,
          "a module lists the namespaces it declares");
    check(declaring.root->namespaces[0].exported && !declaring.root->namespaces[1].exported,
          "the export flag is recorded");
    const auto importer =
        parse_module("import { Color as C, T } from \"./c\";\nconst k = C.Red;\nconst t = T.a;");
    check(importer.root->unresolved_namespace_reads.contains("C"),
          "an imported name read as a member is recorded");
    NamespaceTable table;
    collect_imported_namespaces(*importer.root, *declaring.root, "./c", table);
    check(table.size() == 1 && table.contains("C"), "only an exported namespace is imported");
    FrontEndOptions options;
    options.imported_namespaces = &table;
    check_eq(dump(*parse_module("import { Color as C } from \"./c\";\nconst k = C.Red;\n"
                                "type X = typeof C[keyof typeof C];",
                                Limits{}, options)
                       .root),
             dump(*parse_module("import { Color as C } from \"./c\";\nconst k = \"red\";\n"
                                "type X = \"red\";")
                       .root),
             "an imported namespace resolves reads and typeof types");
}

// A named string type is replaced by what it names wherever a type is written.
void test_named_string_types() {
    const std::string aliases = "type S = \"a\" | \"b\";\ntype Id = string;\n";
    check_eq(dump_module(aliases + "type P = { s: S; i: Id; w: S | \"c\" };"),
             dump_module(aliases + "type P = { s: \"a\" | \"b\"; i: string; "
                                   "w: \"a\" | \"b\" | \"c\" };"),
             "members and unions of a named string type");
    check(dump_module(aliases + "type P = { l: S[]; o: S | null };").find("invalid") ==
              std::string::npos,
          "lists and optionals of a named string type parse");
    const auto declaring = parse_module("export type S = \"a\" | \"b\";\nexport type Id = string;");
    const auto importer = parse_module("import type { S as T, Id } from \"./t\";\n"
                                       "type P = { s: T; i: Id };");
    NamespaceTable table;
    collect_imported_namespaces(*importer.root, *declaring.root, "./t", table);
    FrontEndOptions options;
    options.imported_namespaces = &table;
    check_eq(dump(*parse_module("import type { S as T, Id } from \"./t\";\n"
                                "type P = { s: T; i: Id };",
                                Limits{}, options)
                       .root),
             dump(*parse_module("import type { S as T, Id } from \"./t\";\n"
                                "type P = { s: \"a\" | \"b\"; i: string };")
                       .root),
             "an imported string type resolves under its local name");
    check_eq(codes(parse_module("type A = B;\ntype B = A;\ntype P = { a: A };")), "",
             "a cycle of aliases is left for lowering to report");
}

} // namespace

int main() {
    test_named_string_types();
    test_forms();
    test_declared_after_use();
    test_generic_type_aliases();
    return finish("jsx type forms tests");
}
