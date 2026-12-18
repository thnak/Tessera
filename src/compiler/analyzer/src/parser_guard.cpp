// SPDX-License-Identifier: MIT

// ADR-140 section 2 (#1796): the parser half of user type guards. A helper written
// `function isDog(v: unknown): v is Dog { return <predicate>; }` gets a `v is T` return type and,
// in the interpreted tier, one returned predicate expression. In the compiled tier the return type
// is the `TESSERA_TIER_DYNAMIC_TYPE_GUARD` diagnostic and the body is skipped like any helper.

#include "parser_internal.hpp"

namespace tessera::compiler::jsx {

// The return type `v is T` of a user type guard helper. Not a predicate returns null after
// restoring the checkpoint so the caller parses an ordinary return type.
TypePtr Parser::parse_type_predicate() {
    const std::uint32_t begin = cur_.span.offset;
    if (!at_name()) {
        return nullptr;
    }
    const std::string param(cur_.text);
    const Checkpoint saved = checkpoint();
    advance(LexMode::Code);
    if (!(cur_.kind == TokenKind::Identifier && cur_.text == "is")) {
        restore(std::move(saved));
        return nullptr;
    }
    advance(LexMode::Code);
    TypePtr target = parse_type_expr();
    if (!target) {
        return nullptr;
    }
    auto predicate = std::make_unique<TypeNode>();
    predicate->kind = TypeKind::Predicate;
    predicate->text = param;
    predicate->children.push_back(std::move(target));
    predicate->span = span_from(begin);
    if (!finish_node(*predicate)) {
        return nullptr;
    }
    if (tier_ == Tier::Compiled) {
        report("TESSERA_TIER_DYNAMIC_TYPE_GUARD",
               "a user type guard (`is` return type) is a dynamic feature and is interpreted tier "
               "only",
               predicate->span,
               "write a plain boolean predicate, or compile the unit for the interpreted tier");
    } else {
        note_dynamic("type-guard");
    }
    return predicate;
}

void Parser::check_type_guard_param(const ModuleItem& item) {
    const bool one_param =
        item.helper_params.size() == 1 && item.helper_params[0].name == item.type->text;
    if (one_param) {
        return;
    }
    report("TESSERA_JSX_SUBSET_TYPES",
           "a type guard takes one parameter named `" + item.type->text + "`", item.type->span,
           "write `function isX(" + item.type->text + ": unknown): " + item.type->text +
               " is T { return <predicate>; }`");
}

bool Parser::parse_guard_body(ModuleItem& item) {
    if (!cur_.is_keyword("return")) {
        fail_unexpected("`return`");
        return false;
    }
    advance(LexMode::Code);
    item.guard_body = parse_expr();
    if (!item.guard_body || !expect_semicolon() || !expect_punct("}", LexMode::Code)) {
        return false;
    }
    in_component_ = false;
    return !fatal_;
}

} // namespace tessera::compiler::jsx
