// SPDX-License-Identifier: MIT

// Template, array and object literals (docs/specs/jsx-subset-v1.md sections 3.4, 8.4, 8.5).

#include "parser_internal.hpp"

namespace tessera::compiler::jsx {

ExprPtr Parser::parse_template() {
    const std::uint32_t begin = cur_.span.offset;
    std::vector<std::string> strings;
    std::vector<ExprPtr> substitutions;
    strings.push_back(std::move(cur_.value));
    while (true) {
        advance(LexMode::Code);
        ExprPtr substitution = parse_expr();
        if (!substitution) {
            return nullptr;
        }
        substitutions.push_back(std::move(substitution));
        if (!at_punct("}")) {
            fail_unexpected("`}` to close the template substitution");
            return nullptr;
        }
        advance_template();
        if (cur_.kind != TokenKind::TemplateMiddle && cur_.kind != TokenKind::TemplateTail) {
            fail_unexpected("the rest of the template literal");
            return nullptr;
        }
        const bool last = cur_.kind == TokenKind::TemplateTail;
        strings.push_back(std::move(cur_.value));
        if (last) {
            break;
        }
    }
    advance(LexMode::Code);
    ExprPtr expr = make_expr(ExprKind::Template, begin);
    expr->template_strings = std::move(strings);
    expr->operands = std::move(substitutions);
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

ExprPtr Parser::parse_array() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code);
    std::vector<ExprPtr> elements;
    while (!fatal_ && !at_punct("]")) {
        if (at_punct("...")) {
            // ADR-111 item 3: `...list` is kept as a Spread element; lowering turns the array into
            // one `listConcat` and rejects a spread whose source is not a list expression.
            const std::uint32_t spread_begin = cur_.span.offset;
            advance(LexMode::Code);
            ExprPtr source = parse_expr();
            if (!source) {
                return nullptr;
            }
            ExprPtr spread = make_expr(ExprKind::Spread, spread_begin);
            spread->operands.push_back(std::move(source));
            if (!finish_node(*spread)) {
                return nullptr;
            }
            elements.push_back(std::move(spread));
            if (!at_punct(",")) {
                break;
            }
            advance(LexMode::Code);
            continue;
        }
        ExprPtr element = parse_expr();
        if (!element) {
            return nullptr;
        }
        elements.push_back(std::move(element));
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
    }
    if (!expect_punct("]", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr expr = make_expr(ExprKind::Array, begin);
    expr->operands = std::move(elements);
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

ExprPtr Parser::parse_object() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code);
    std::vector<ObjectProperty> properties;
    std::vector<ExprPtr> computed_keys;
    bool any_computed = false;
    ExprPtr spread_base;
    std::size_t spread_base_position = 0;
    std::vector<ExprPtr> spread_parts;
    std::vector<std::size_t> spread_positions;
    while (!fatal_ && !at_punct("}")) {
        // ADR-066 item 3: `{ ...record, field: value }` updates a record value with known fields
        // (ADR-051). In the compiled tier the base must be the first entry and appear once, so
        // the written members are unambiguous. The interpreted tier (ADR-140 section 3.3, #1798)
        // accepts any number of spreads at any position; each is merged at its source position.
        if (at_punct("...")) {
            if (tier_ != Tier::Interpreted && (spread_base || !properties.empty())) {
                fail("TESSERA_JSX_SUBSET_LITERAL",
                     "a record spread must be the first entry of the object literal", cur_.span,
                     "write `{ ...state, field: value }`");
                return nullptr;
            }
            advance(LexMode::Code);
            ExprPtr part = parse_expr();
            if (!part) {
                return nullptr;
            }
            if (!spread_base) {
                spread_base = std::move(part);
                spread_base_position = properties.size();
            } else {
                spread_parts.push_back(std::move(part));
                spread_positions.push_back(properties.size());
            }
            if (!at_punct(",") && !at_punct("}")) {
                fail_unexpected("`,` or `}`");
                return nullptr;
            }
            if (at_punct(",")) {
                advance(LexMode::Code);
            }
            continue;
        }
        ObjectProperty property;
        ExprPtr key_expr;
        property.key_span = cur_.span;
        if (cur_.kind == TokenKind::Identifier || cur_.kind == TokenKind::Keyword) {
            property.key = std::string(cur_.text);
        } else if (cur_.kind == TokenKind::String) {
            property.key = std::move(cur_.value);
            property.key_is_string = true;
        } else if (at_punct("[")) {
            // ADR-111 item 4: a computed key names an entry of a `Record<string, T>`; the
            // lowering turns the literal into map operations and rejects it anywhere a record
            // or style object is expected.
            advance(LexMode::Code);
            key_expr = parse_expr();
            if (!key_expr || !expect_punct("]", LexMode::Code)) {
                return nullptr;
            }
            if (!at_punct(":")) {
                fail_unexpected("`:`");
                return nullptr;
            }
        } else {
            fail_unexpected("a property name");
            return nullptr;
        }
        if (!key_expr) {
            advance(LexMode::Code);
        }
        if (at_punct(":")) {
            advance(LexMode::Code);
            property.value = parse_expr();
        } else if (script_ && !key_expr && at_punct("(")) {
            property.value = parse_function_value(property.key_span.offset, false); // `name() {}`
        } else if (!property.key_is_string && (at_punct(",") || at_punct("}"))) {
            property.value = make_expr(ExprKind::Identifier, property.key_span.offset);
            property.value->span = property.key_span;
            property.value->text = property.key;
        } else {
            fail_unexpected("`:`");
        }
        if (!property.value) {
            return nullptr;
        }
        properties.push_back(std::move(property));
        any_computed = any_computed || key_expr != nullptr;
        computed_keys.push_back(std::move(key_expr));
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
    }
    if (!expect_punct("}", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr expr = make_expr(ExprKind::Object, begin);
    expr->properties = std::move(properties);
    expr->spread_base = std::move(spread_base);
    expr->spread_base_position = spread_base_position;
    expr->spread_parts = std::move(spread_parts);
    expr->spread_positions = std::move(spread_positions);
    if (any_computed) {
        expr->computed_keys = std::move(computed_keys);
    }
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

} // namespace tessera::compiler::jsx
