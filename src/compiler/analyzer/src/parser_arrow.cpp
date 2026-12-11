// SPDX-License-Identifier: MIT

// The parenthesized/arrow disambiguation and the arrow parameter pattern
// (docs/specs/jsx-subset-v1.md sections 8.1 and 9), split from parser_primary.cpp by size.

#include "parser_internal.hpp"

#include <utility>

namespace tessera::compiler::jsx {

ExprPtr Parser::parse_parenthesized_or_arrow() {
    const std::uint32_t begin = cur_.span.offset;
    // `(a, b) =>` and `(expr)` share a prefix, so try the arrow parameter list first and back
    // out (tokens, comments and diagnostics) when it is not one.
    Checkpoint saved = checkpoint();
    ArrowSignature signature;
    advance(LexMode::Code);
    const bool allow_pattern = std::exchange(allow_param_pattern_, false);
    const bool allow_array = std::exchange(allow_array_param_, false);
    bool params_ok = true;
    if (allow_array && at_punct("[")) {
        if (parse_array_pattern(signature.array_pattern)) {
            signature.params = signature.array_pattern;
            for (std::size_t i = 0; i < signature.params.size(); ++i) {
                signature.types.emplace_back(nullptr);
            }
        } else {
            params_ok = false;
        }
    }
    if (allow_pattern && at_punct("{")) {
        if (parse_param_pattern(signature.pattern)) {
            signature.params.emplace_back("{}");
            signature.types.emplace_back(nullptr);
        } else {
            params_ok = false;
        }
    }
    while (params_ok && signature.pattern.empty() && signature.array_pattern.empty() &&
           !at_punct(")")) {
        if (!at_name()) {
            params_ok = false;
            break;
        }
        signature.params.emplace_back(cur_.text);
        advance(LexMode::Code);
        TypePtr type;
        if (at_punct(":")) { // typed parameter of a native handler (spec 9.3)
            advance(LexMode::Code);
            type = parse_type_expr();
            if (!type) {
                params_ok = false;
                break;
            }
        }
        signature.types.push_back(std::move(type));
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
    }
    if (params_ok && at_punct(")")) {
        advance(LexMode::Code);
        // `(a: T): R =>`. In the then-branch of `c ? (a) : b => d` the colon belongs to the
        // conditional, so a return type is not tried there.
        if (at_punct(":") && conditional_then_depth_ == 0) {
            advance(LexMode::Code);
            signature.return_type = parse_type_expr();
            params_ok = signature.return_type != nullptr;
        }
        if (params_ok && at_punct("=>")) {
            return parse_arrow(begin, std::move(signature));
        }
    }
    fatal_ = false; // an error inside the attempt is re-found, or not, by the real parse
    restore(std::move(saved));
    advance(LexMode::Code);
    ExprPtr inner = parse_expr();
    if (!inner) {
        return nullptr;
    }
    if (!at_punct(")")) {
        fail_unexpected("`)`");
        return nullptr;
    }
    advance(LexMode::Code);
    inner->span = span_from(begin); // the node covers its parentheses
    return inner;
}

// `{ a, b: c }` of an arrow parameter: shorthand and renamed members, no defaults, no nesting.
bool Parser::parse_param_pattern(std::vector<ParamBinding>& pattern) {
    advance(LexMode::Code); // past `{`
    while (at_name()) {
        ParamBinding binding{std::string(cur_.text), std::string(cur_.text)};
        advance(LexMode::Code);
        if (at_punct(":")) {
            advance(LexMode::Code);
            if (!at_name()) {
                return false;
            }
            binding.local = std::string(cur_.text);
            advance(LexMode::Code);
        }
        pattern.push_back(std::move(binding));
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
    }
    if (pattern.empty() || !at_punct("}")) {
        return false;
    }
    advance(LexMode::Code);
    return true;
}

} // namespace tessera::compiler::jsx
