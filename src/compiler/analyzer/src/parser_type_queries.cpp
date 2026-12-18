// SPDX-License-Identifier: MIT

// Type-query forms split from parser_type.cpp when that file reached the 500-line hard limit:
// homogeneous tuples, string-literal unions, `(typeof X)[number]` and `keyof typeof X`.

#include "parser_internal.hpp"

#include <utility>

namespace tessera::compiler::jsx {
namespace {

TypePtr make_type(TypeKind kind, Span span) {
    auto type = std::make_unique<TypeNode>();
    type->kind = kind;
    type->span = span;
    return type;
}

// Structural equality of two parsed type trees, ignoring spans. Used by the homogeneous-tuple
// check: `[string, string]` normalizes to the `string[]` IR type, while a mixed tuple has no IR
// spelling.
bool same_type_shape(const TypeNode& left, const TypeNode& right) {
    if (left.kind != right.kind || left.text != right.text ||
        left.children.size() != right.children.size() || left.param_names != right.param_names ||
        left.members.size() != right.members.size()) {
        return false;
    }
    for (std::size_t i = 0; i < left.children.size(); ++i) {
        if (!left.children[i] || !right.children[i] ||
            !same_type_shape(*left.children[i], *right.children[i])) {
            return false;
        }
    }
    for (std::size_t i = 0; i < left.members.size(); ++i) {
        if (left.members[i].name != right.members[i].name ||
            left.members[i].optional != right.members[i].optional || !left.members[i].type ||
            !right.members[i].type ||
            !same_type_shape(*left.members[i].type, *right.members[i].type)) {
            return false;
        }
    }
    return true;
}

} // namespace

// Built-in scalar type names that can never be a string-literal union alias, so a `Record` key
// spelled as one is rejected at parse time (aliases may be declared later and are resolved once
// the module has been parsed).
bool is_non_string_record_key(std::string_view name) {
    constexpr std::string_view kNames[] = {
        "int",     "float",    "double",   "int8_t",   "int16_t",  "int32_t",  "int64_t",
        "uint8_t", "uint16_t", "uint32_t", "uint64_t", "bool",     "boolean",  "number",
        "void",    "null",     "length",   "color",    "node_ref", "children", "element"};
    for (const std::string_view candidate : kNames) {
        if (candidate == name) {
            return true;
        }
    }
    return false;
}

bool is_string_literal_type(const TypeNode& type) {
    if (type.kind == TypeKind::StringLiteral) {
        return true;
    }
    if (type.kind != TypeKind::Union || type.children.empty()) {
        return false;
    }
    for (const TypePtr& child : type.children) {
        if (!child || child->kind != TypeKind::StringLiteral) {
            return false;
        }
    }
    return true;
}

// Issue #1884: a homogeneous tuple (`[string, string]`) has the IR type of the array with the same
// element type; a mixed tuple has no V1 IR form and is reported with the fix.
TypePtr Parser::parse_tuple_type(std::uint32_t begin) {
    advance(LexMode::Code);
    std::vector<TypePtr> elements;
    while (!fatal_ && !at_punct("]")) {
        TypePtr element = parse_type_expr();
        if (!element) {
            return nullptr;
        }
        elements.push_back(std::move(element));
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
        if (at_punct("]")) {
            break; // a trailing comma
        }
    }
    if (!expect_punct("]", LexMode::Code)) {
        return nullptr;
    }
    if (elements.empty()) {
        fail("TESSERA_JSX_SUBSET_TYPES", "a tuple type needs at least one element type",
             span_from(begin), "use an array type such as `int[]`");
        return nullptr;
    }
    for (std::size_t i = 1; i < elements.size(); ++i) {
        if (!same_type_shape(*elements[0], *elements[i])) {
            // ADR-140 section 2: a heterogeneous tuple is a dynamic feature; interpreted only.
            if (tier_ == Tier::Compiled) {
                report("TESSERA_TIER_DYNAMIC_TUPLE",
                       "a heterogeneous tuple type is a dynamic feature and is interpreted tier "
                       "only",
                       span_from(begin),
                       "use an array type such as `int[]`, or compile the unit for the "
                       "interpreted tier");
                return nullptr;
            }
            note_dynamic("tuple");
            TypePtr tuple = make_type(TypeKind::Tuple, span_from(begin));
            tuple->children = std::move(elements);
            if (!finish_node(*tuple)) {
                return nullptr;
            }
            return tuple;
        }
    }
    TypePtr array = make_type(TypeKind::Array, span_from(begin));
    array->children.push_back(std::move(elements[0]));
    if (!finish_node(*array)) {
        return nullptr;
    }
    return array;
}

// A union of string-literal types for a set of names (issue #1884's `typeof` queries); one value
// is a single literal, not a one-member union.
TypePtr Parser::make_string_literal_union(const std::vector<std::string>& values, Span span) {
    if (values.size() == 1) {
        TypePtr literal = make_type(TypeKind::StringLiteral, span);
        literal->text = values.front();
        return literal;
    }
    TypePtr uni = make_type(TypeKind::Union, span);
    for (const std::string& value : values) {
        TypePtr literal = make_type(TypeKind::StringLiteral, span);
        literal->text = value;
        uni->children.push_back(std::move(literal));
    }
    return finish_node(*uni) ? std::move(uni) : nullptr;
}

// Issue #1884: `(typeof X)[number]` over a top-level constant array of string literals. App's
// `const screens = ["dashboard", "settings", "controls"] as const; type Screen = (typeof
// screens)[number];` is the motivating form: the element type is the union of the literals.
TypePtr Parser::parse_parenthesized_typeof(std::uint32_t begin) {
    advance(LexMode::Code); // past `(`
    if (!cur_.is_keyword("typeof")) {
        fail_unexpected("`typeof`");
        return nullptr;
    }
    advance(LexMode::Code); // past `typeof`
    if (cur_.kind != TokenKind::Identifier) {
        fail("TESSERA_JSX_SUBSET_TYPES", "`(typeof X)[number]` needs the name of an array constant",
             span_from(begin),
             "write the union of string literals, or declare `const X = \"a\", \"b\"`");
        return nullptr;
    }
    const std::string name(cur_.text);
    advance(LexMode::Code);
    if (!expect_punct(")", LexMode::Code) || !expect_punct("[", LexMode::Code)) {
        return nullptr;
    }
    if (cur_.kind != TokenKind::Identifier || cur_.text != "number") {
        fail("TESSERA_JSX_SUBSET_TYPES", "only `(typeof " + name + ")[number]` is supported",
             span_from(begin), "index a tuple type with `number`");
        return nullptr;
    }
    advance(LexMode::Code);
    if (!expect_punct("]", LexMode::Code)) {
        return nullptr;
    }
    const auto found = const_string_arrays_.find(name);
    if (found == const_string_arrays_.end() || found->second.empty()) {
        fail("TESSERA_JSX_SUBSET_TYPES",
             "`(typeof " + name +
                 ")[number]` needs a top-level string-literal array constant "
                 "declared earlier",
             span_from(begin),
             "declare `const " + name +
                 " = [\"a\", \"b\"] as const;` before its use, or write "
                 "the union of string literals");
        return nullptr;
    }
    TypePtr result = make_string_literal_union(found->second, span_from(begin));
    if (!result) {
        return nullptr;
    }
    return result;
}

// Issue #1884: `keyof typeof X` over a top-level map-typed constant (the keys are `string`) or a
// literal object namespace (the union of its member names). Console's
// `const presets: Record<string, Preset[]> = {...}; function Lcd({ unit }: { unit: keyof typeof
// presets })` is the motivating form.
TypePtr Parser::parse_keyof_typeof(std::uint32_t begin) {
    advance(LexMode::Code); // past `typeof`
    if (cur_.kind != TokenKind::Identifier) {
        fail("TESSERA_JSX_SUBSET_TYPES", "`keyof typeof X` needs the name of a declared constant",
             span_from(begin),
             "write `string`, or declare `const X: Record<string, T> = ...;` before its use");
        return nullptr;
    }
    const std::string name(cur_.text);
    advance(LexMode::Code);
    if (const_map_consts_.contains(name)) {
        TypePtr result = make_type(TypeKind::Name, span_from(begin));
        result->text = "string";
        return result;
    }
    const auto space = value_namespaces_.find(name);
    if (space != value_namespaces_.end() && !space->second.empty()) {
        std::vector<std::string> keys;
        keys.reserve(space->second.size());
        for (const NamespaceMember& member : space->second) {
            keys.push_back(member.name);
        }
        return make_string_literal_union(keys, span_from(begin));
    }
    fail("TESSERA_JSX_SUBSET_TYPES",
         "`keyof typeof " + name +
             "` needs a top-level constant with a `Record`/`Map` type or a "
             "literal object declared earlier",
         span_from(begin),
         "write `string`, or declare `const " + name +
             ": Record<string, T> = ...;` before its "
             "use");
    return nullptr;
}

} // namespace tessera::compiler::jsx
