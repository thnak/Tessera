// SPDX-License-Identifier: MIT

// Issue #1884: generic type aliases and generic component declarations. A generic alias is
// instantiated at each application by substituting its type arguments into the declared body, so
// every later pass (rules, lowering, IR) sees the concrete object/array/union type it already
// knows. Parameters are erased: a type-parameter reference left in a generic component body is
// an ordinary name for the lowering (which rejects it if the IR cannot represent it).

#include "parser_internal.hpp"

#include <string>
#include <utility>

namespace tessera::compiler::jsx {
namespace {

TypePtr make_type(TypeKind kind, Span span) {
    auto type = std::make_unique<TypeNode>();
    type->kind = kind;
    type->span = span;
    return type;
}

// Deep clone with parameter substitution. A parameter name is matched only when it has no generic
// arguments (`T`), so a same-named concrete type `T<X>` is untouched. A substituted argument is
// cloned so each use owns its tree, and the application's span is used for a replaced node so a
// later diagnostic about that type points at the written application.
TypePtr substitute_node(const TypeNode& node, const std::vector<TypeParam>& params,
                        const std::vector<TypePtr>& args, Span call_span) {
    if (node.kind == TypeKind::Name && node.children.empty()) {
        for (std::size_t i = 0; i < params.size(); ++i) {
            if (params[i].name != node.text) {
                continue;
            }
            TypePtr copy = substitute_node(*args[i], {}, {}, call_span);
            if (copy != nullptr) {
                copy->span = call_span;
            }
            return copy;
        }
    }
    auto copy = std::make_unique<TypeNode>();
    copy->kind = node.kind;
    copy->span = node.span;
    copy->height = node.height;
    copy->text = node.text;
    copy->param_names = node.param_names;
    for (const TypePtr& child : node.children) {
        copy->children.push_back(child ? substitute_node(*child, params, args, call_span)
                                       : nullptr);
    }
    for (const TypeMember& member : node.members) {
        copy->members.push_back(TypeMember{
            member.name, member.optional, member.span,
            member.type ? substitute_node(*member.type, params, args, call_span) : nullptr});
    }
    return copy;
}

} // namespace

bool Parser::parse_type_params(ModuleItem& item) {
    if (!expect_punct("<", LexMode::Code)) {
        return false;
    }
    if (at_punct(">")) {
        fail("TESSERA_JSX_SUBSET_TYPES", "a generics list needs at least one type parameter",
             cur_.span, "remove the empty `<>`");
        return false;
    }
    while (!fatal_ && !at_punct(">")) {
        if (cur_.kind != TokenKind::Identifier) {
            fail_unexpected("a type parameter name");
            return false;
        }
        TypeParam param;
        param.name = std::string(cur_.text);
        param.span = cur_.span;
        advance(LexMode::Code);
        if (cur_.is_keyword("extends")) {
            advance(LexMode::Code);
            param.constraint = parse_type_expr();
            if (!param.constraint) {
                return false;
            }
        }
        if (at_punct("=")) {
            // Default type arguments are a separate generic form; V1 accepts the bound only.
            fail("TESSERA_JSX_SUBSET_TYPES", "a default type argument is not supported", cur_.span,
                 "write the type at each use, or remove the `= ...` default");
            return false;
        }
        for (const TypeParam& previous : item.type_params) {
            if (previous.name == param.name) {
                fail("TESSERA_JSX_SUBSET_TYPES",
                     "type parameter `" + param.name + "` is declared twice", param.span,
                     "give each parameter a distinct name");
                return false;
            }
        }
        item.type_params.push_back(std::move(param));
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
    }
    return expect_type_close();
}

// Issue #1884: `keyof Row` where `Row` is a type parameter or alias. The subset's records and
// maps are keyed by strings (`Record<string, V>`, string field names), so the key form is
// `string`; `keyof typeof X` keeps its literal-union normalization in parser_type_queries.cpp.
TypePtr Parser::parse_keyof_type(std::uint32_t begin) {
    // The caller has consumed `keyof`; cur_ is the name.
    if (cur_.kind != TokenKind::Identifier) {
        fail("TESSERA_JSX_SUBSET_TYPES", "`keyof` needs a type name", cur_.span,
             "write `keyof Row`, or `string`");
        return nullptr;
    }
    advance(LexMode::Code);
    TypePtr result = make_type(TypeKind::Name, span_from(begin));
    result->text = "string";
    return result;
}

TypePtr substitute_type_params(const TypeNode& body, const std::vector<TypeParam>& params,
                               const std::vector<TypePtr>& args, Span call_span) {
    if (params.size() != args.size()) {
        return nullptr;
    }
    for (const TypePtr& argument : args) {
        if (!argument) {
            return nullptr;
        }
    }
    return substitute_node(body, params, args, call_span);
}

} // namespace tessera::compiler::jsx
