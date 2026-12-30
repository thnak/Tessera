// SPDX-License-Identifier: MIT

// Type expressions (docs/specs/jsx-subset-v1.md section 5).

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

} // namespace

bool Parser::expect_type_close() {
    if (fatal_) {
        return false;
    }
    if (at_punct(">")) {
        advance(LexMode::Code);
        return true;
    }
    if (cur_.kind == TokenKind::Punct && cur_.text.starts_with('>')) {
        // `Array<Array<int>>` lexes `>>` as one token: consume only its first character.
        const std::uint32_t after_first = cur_.span.offset + 1;
        lexer_.seek(after_first);
        prev_end_ = after_first;
        cur_ = lexer_.next(LexMode::Code);
        return true;
    }
    fail_unexpected("`>`");
    return false;
}

TypePtr Parser::parse_type_expr() {
    if (script_) {
        return skip_type();
    }
    const DepthScope scope(*this);
    if (!scope.entered()) {
        return nullptr;
    }
    const std::uint32_t begin = cur_.span.offset;
    TypePtr first = parse_type_intersection();
    if (!first || !at_punct("|")) {
        return fatal_ ? nullptr : std::move(first);
    }
    TypePtr uni = make_type(TypeKind::Union, Span{});
    uni->children.push_back(std::move(first));
    while (at_punct("|")) {
        advance(LexMode::Code);
        TypePtr next = parse_type_intersection();
        if (!next) {
            return nullptr;
        }
        uni->children.push_back(std::move(next));
    }
    uni->span = span_from(begin);
    return finish_node(*uni) ? std::move(uni) : nullptr;
}

// `A & B` binds tighter than `|`, as in TypeScript. The module-level expansion turns an
// intersection of records into one object type; anywhere else it stays a node the later passes
// reject.
TypePtr Parser::parse_type_intersection() {
    const std::uint32_t begin = cur_.span.offset;
    TypePtr first = parse_type_primary();
    if (!first || !at_punct("&")) {
        return fatal_ ? nullptr : std::move(first);
    }
    TypePtr both = make_type(TypeKind::Intersection, Span{});
    both->children.push_back(std::move(first));
    while (at_punct("&")) {
        advance(LexMode::Code);
        TypePtr next = parse_type_primary();
        if (!next) {
            return nullptr;
        }
        both->children.push_back(std::move(next));
    }
    both->span = span_from(begin);
    return finish_node(*both) ? std::move(both) : nullptr;
}

TypePtr Parser::parse_type_primary() {
    const std::uint32_t begin = cur_.span.offset;
    // `readonly string[]` (issue #660's corpus): TypeScript's immutability modifier has no meaning
    // in the subset, because a value the IR produces is never mutated in place. It is accepted and
    // dropped rather than rejected, so a ported component does not have to delete a keyword that
    // changes nothing. `readonly` is only a modifier when a type follows it; on its own it is a
    // name, which the branch below handles.
    if (cur_.is_keyword("readonly") ||
        (cur_.kind == TokenKind::Identifier && cur_.text == "readonly")) {
        Checkpoint saved = checkpoint();
        advance(LexMode::Code);
        if (cur_.kind == TokenKind::Identifier || at_punct("{") || at_punct("(") || at_punct("[")) {
            return parse_type_primary();
        }
        // Not a modifier after all: rewind and parse it as a name.
        restore(std::move(saved));
    }
    TypePtr type;
    if (cur_.kind == TokenKind::Identifier && cur_.text == "keyof") {
        const Checkpoint saved = checkpoint();
        advance(LexMode::Code);
        if (cur_.is_keyword("typeof")) {
            return parse_keyof_typeof(begin);
        }
        if (cur_.kind == TokenKind::Identifier) {
            return parse_keyof_type(begin);
        }
        restore(std::move(saved));
    }
    if (cur_.kind == TokenKind::Identifier) {
        std::string name(cur_.text);
        Span name_span = cur_.span;
        advance(LexMode::Code);
        // A qualified type name (`React.ReactNode`, `JSX.Element`, ADR-131) is one name: the
        // element types a React prop is written with live in a namespace.
        while (!fatal_ && at_punct(".")) {
            advance(LexMode::Code);
            if (cur_.kind != TokenKind::Identifier) {
                fail_unexpected("a type name after `.`");
                return nullptr;
            }
            name += ".";
            name += cur_.text;
            name_span = span_from(begin);
            advance(LexMode::Code);
        }
        type = make_type(TypeKind::Name, name_span);
        type->text = name;
        // ADR-058 typing rule 3: the two types a port reaches for first get their own stable code
        // and a one-line fix, so `port-check` can surface them as a single edit each.
        if (name == "any") {
            report("TESSERA_JSX_TYPE_ANY", "`" + name + "` is not a Tessera type", name_span,
                   "write the concrete type, or declare a record: `type Item = { id: string }`");
        } else if (name == "unknown") {
            // ADR-140 section 2: the dynamic JSON value is accepted only in the interpreted tier.
            if (tier_ == Tier::Compiled) {
                report("TESSERA_TIER_DYNAMIC_UNKNOWN",
                       "`unknown` is a dynamic type and is interpreted tier only", name_span,
                       "write a concrete type, or compile the unit for the interpreted tier "
                       "(ADR-140)");
            } else {
                note_dynamic("unknown");
            }
        } else if ((name == "Record" || name == "Map" || name == "ReadonlyMap") && !at_punct("<")) {
            report("TESSERA_JSX_TYPE_MAP", "`" + name + "` needs its type arguments", name_span,
                   "write `" + name + "<string, T>` (ADR-111 item 4)");
        } else if (name == "never" || name == "object" || name == "Function") {
            report("TESSERA_JSX_SUBSET_TYPES", "type `" + excerpt(name) + "` is not supported",
                   name_span, "use the types of the subset specification, section 5");
        } else if (name == "number") {
            report("TESSERA_JSX_TYPE_NUMBER", "bare `number` is not a Tessera type", name_span,
                   number_type_hint(number_context_));
        }
        // `z.infer<typeof schema>` (#1532): the forms shim reads the schema itself, so the type is
        // only a name. Nothing reads its members, and a use outside a form fails as any unknown.
        if (at_punct("<") && (name == "z.infer" || name == "z.input" || name == "z.output")) {
            advance(LexMode::Code);
            if (cur_.is_keyword("typeof")) {
                advance(LexMode::Code);
                if (cur_.kind == TokenKind::Identifier) {
                    advance(LexMode::Code);
                    if (expect_punct(">", LexMode::Code)) {
                        return type;
                    }
                }
            }
            fail_unexpected("`typeof schema>`");
            return nullptr;
        }
        if (at_punct("<")) {
            advance(LexMode::Code);
            while (!fatal_) {
                TypePtr argument = parse_type_expr();
                if (!argument) {
                    return nullptr;
                }
                type->children.push_back(std::move(argument));
                if (!at_punct(",")) {
                    break;
                }
                advance(LexMode::Code);
            }
            if (!expect_type_close()) {
                return nullptr;
            }
            type->span = span_from(begin);
            // ADR-111 item 4: `Record<string, T>` and `Map<string, T>` are the keyed collection
            // `map<string,T>`; lowering reads the two arguments. Issue #1884 also accepts a
            // string-literal type or union as a key (an enum-like key set), normalized to
            // `string` here; a name that may be an alias is resolved by the module expansion.
            if (name == "Record" || name == "Map" || name == "ReadonlyMap") {
                TypePtr* key =
                    type->children.size() == 2 && type->children[0] ? &type->children[0] : nullptr;
                bool key_ok = false;
                if (key != nullptr && (*key)->kind == TypeKind::Name) {
                    const bool is_string = (*key)->text == "string" && (*key)->children.empty();
                    const bool needs_alias = !is_string && (*key)->children.empty() &&
                                             !is_non_string_record_key((*key)->text);
                    key_ok = is_string || needs_alias;
                } else if (key != nullptr && is_string_literal_type(**key)) {
                    TypePtr normalized = make_type(TypeKind::Name, (*key)->span);
                    normalized->text = "string";
                    *key = std::move(normalized);
                    key_ok = true;
                }
                if (!key_ok) {
                    const Span span = key != nullptr ? (*key)->span : name_span;
                    report("TESSERA_JSX_TYPE_MAP",
                           "`" + name + "` keys must be `string` or a string-literal union", span,
                           "write `" + name + "<string, T>` or a union of string literals");
                }
            }
            // ADR-111 item 4: `Set<T>` is a list of unique members, so it is the array type `T[]`
            // from here on and every later pass sees one list type.
            if ((name == "Set" || name == "ReadonlySet") && type->children.size() == 1) {
                TypePtr list = make_type(TypeKind::Array, span_from(begin));
                list->children.push_back(std::move(type->children.front()));
                if (!finish_node(*list)) {
                    return nullptr;
                }
                type = std::move(list);
            }
        } else if (name == "Set" || name == "ReadonlySet") {
            report("TESSERA_JSX_TYPE_MAP", "`" + name + "` needs its element type", name_span,
                   "write `Set<string>`");
        }
    } else if (cur_.is_keyword("null") || cur_.is_keyword("void")) {
        // `void` is not in the section 5 grammar but section 9.3 writes `): void` for handlers.
        const std::string name(cur_.text);
        advance(LexMode::Code);
        type = make_type(TypeKind::Name, span_from(begin));
        type->text = name;
    } else if (cur_.kind == TokenKind::String) {
        std::string value = std::move(cur_.value);
        advance(LexMode::Code);
        type = make_type(TypeKind::StringLiteral, span_from(begin));
        type->text = std::move(value);
    } else if (at_punct("{")) {
        type = parse_type_object(begin);
    } else if (at_punct("(")) {
        Checkpoint saved = checkpoint();
        advance(LexMode::Code);
        const bool parenthesized_typeof = cur_.is_keyword("typeof");
        restore(std::move(saved));
        type =
            parenthesized_typeof ? parse_parenthesized_typeof(begin) : parse_type_function(begin);
        if (parenthesized_typeof) {
            return fatal_ ? nullptr : std::move(type);
        }
    } else if (at_punct("[")) {
        type = parse_tuple_type(begin);
    } else if (cur_.is_keyword("typeof")) {
        type = parse_typeof_values(begin);
        if (!type) {
            return nullptr;
        }
    } else if (cur_.is_keyword("interface") || cur_.is_keyword("enum")) {
        fail("TESSERA_JSX_SUBSET_TYPES", "`" + std::string(cur_.text) + "` types are not supported",
             cur_.span, "use the types of the subset specification, section 5");
        return nullptr;
    } else {
        fail_unexpected("a type");
        return nullptr;
    }
    if (!type) {
        return nullptr;
    }
    while (!fatal_ && at_punct("[")) {
        advance(LexMode::Code);
        if (!expect_punct("]", LexMode::Code)) {
            return nullptr;
        }
        TypePtr array = make_type(TypeKind::Array, span_from(begin));
        array->children.push_back(std::move(type));
        if (!finish_node(*array)) {
            return nullptr;
        }
        type = std::move(array);
    }
    return fatal_ ? nullptr : std::move(type);
}

// ADR-058 typing rule 1 (#547): `typeof NS[keyof typeof NS]` is the type of the values of an `as
// const` object, which is the union of its string literals. It needs the namespace declared earlier
// in the file; any other `typeof` is rejected with the fix.
TypePtr Parser::parse_typeof_values(std::uint32_t begin) {
    const auto reject = [&](const std::string& message, const std::string& fix) -> TypePtr {
        fail("TESSERA_JSX_SUBSET_TYPES", message, span_from(begin), fix);
        return nullptr;
    };
    const std::string kUseUnion = "write the union of string literals, or use the enum's name";
    advance(LexMode::Code); // `typeof`
    if (cur_.kind != TokenKind::Identifier) {
        return reject("`typeof` types are not supported", kUseUnion);
    }
    const std::string name(cur_.text);
    advance(LexMode::Code);
    const auto space = value_namespaces_.find(name);
    const bool indexed = at_punct("[");
    if (space == value_namespaces_.end()) {
        unresolved_member_reads_.insert(name);
    }
    if (!indexed || space == value_namespaces_.end()) {
        return reject("`typeof` types are only supported as `typeof X[keyof typeof X]` over an `as "
                      "const` object declared earlier",
                      kUseUnion);
    }
    advance(LexMode::Code);
    bool shaped = cur_.text == "keyof";
    if (shaped) {
        advance(LexMode::Code);
        shaped = cur_.is_keyword("typeof");
    }
    if (shaped) {
        advance(LexMode::Code);
        shaped = cur_.kind == TokenKind::Identifier && cur_.text == name;
    }
    if (!shaped) {
        return reject("only `typeof " + name + "[keyof typeof " + name + "]` is supported",
                      kUseUnion);
    }
    advance(LexMode::Code);
    if (!expect_punct("]", LexMode::Code)) {
        return nullptr;
    }
    TypePtr uni = make_type(TypeKind::Union, span_from(begin));
    for (const NamespaceMember& member : space->second) {
        if (member.kind != ExprKind::String) {
            return reject("`typeof " + name + "` has a non-string value", kUseUnion);
        }
        TypePtr literal = make_type(TypeKind::StringLiteral, span_from(begin));
        literal->text = member.text;
        uni->children.push_back(std::move(literal));
    }
    if (uni->children.size() == 1) {
        return std::move(uni->children[0]);
    }
    return uni;
}

TypePtr Parser::parse_type_object(std::uint32_t begin) {
    advance(LexMode::Code); // past `{`
    std::vector<TypeMember> members;
    while (!fatal_ && !at_punct("}")) {
        if (cur_.kind != TokenKind::Identifier && cur_.kind != TokenKind::Keyword) {
            fail_unexpected("a member name");
            return nullptr;
        }
        TypeMember member;
        member.name = std::string(cur_.text);
        const std::uint32_t member_begin = cur_.span.offset;
        advance(LexMode::Code);
        if (at_punct("?")) {
            member.optional = true;
            advance(LexMode::Code);
        }
        if (!expect_punct(":", LexMode::Code)) {
            return nullptr;
        }
        // The member name tells a likely `int` from a likely `float` (ADR-111 item 5); a nested
        // object type sets its own context, so the outer one is restored afterwards.
        std::string outer_context = std::exchange(number_context_, member.name);
        member.type = parse_type_expr();
        number_context_ = std::move(outer_context);
        if (!member.type) {
            return nullptr;
        }
        member.span = span_from(member_begin);
        members.push_back(std::move(member));
        if (at_punct(";") || at_punct(",")) {
            advance(LexMode::Code);
        } else {
            break;
        }
    }
    if (!expect_punct("}", LexMode::Code)) {
        return nullptr;
    }
    TypePtr type = make_type(TypeKind::Object, span_from(begin));
    type->members = std::move(members);
    return finish_node(*type) ? std::move(type) : nullptr;
}

TypePtr Parser::parse_type_function(std::uint32_t begin) {
    advance(LexMode::Code); // past `(`
    TypePtr type = make_type(TypeKind::Function, Span{});
    while (!fatal_ && !at_punct(")")) {
        if (cur_.kind != TokenKind::Identifier) {
            fail_unexpected("a parameter name");
            return nullptr;
        }
        type->param_names.emplace_back(cur_.text);
        advance(LexMode::Code);
        if (!expect_punct(":", LexMode::Code)) {
            return nullptr;
        }
        TypePtr parameter = parse_type_expr();
        if (!parameter) {
            return nullptr;
        }
        type->children.push_back(std::move(parameter));
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
    }
    if (!expect_punct(")", LexMode::Code) || !expect_punct("=>", LexMode::Code)) {
        return nullptr;
    }
    TypePtr result = parse_type_expr();
    if (!result) {
        return nullptr;
    }
    type->children.push_back(std::move(result));
    type->span = span_from(begin);
    return finish_node(*type) ? std::move(type) : nullptr;
}

// `useState<int>(0)`: after the callee, `<` may open type arguments. Only checked when the
// result is followed by `(`; otherwise this was a comparison and everything is rewound.
bool Parser::parse_call_type_args(std::vector<TypePtr>& type_args) {
    Checkpoint saved = checkpoint();
    advance(LexMode::Code); // past `<`
    std::vector<TypePtr> parsed;
    bool ok = true;
    while (!fatal_) {
        TypePtr argument = parse_type_expr();
        if (!argument) {
            ok = false;
            break;
        }
        parsed.push_back(std::move(argument));
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
    }
    ok = ok && !fatal_ && expect_type_close() && at_punct("(");
    if (!ok) {
        fatal_ = false;
        restore(std::move(saved));
        return false;
    }
    type_args = std::move(parsed);
    return true;
}

} // namespace tessera::compiler::jsx
