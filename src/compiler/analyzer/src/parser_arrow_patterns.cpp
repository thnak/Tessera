// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): interpreted-tier arrow and function parameter destructuring.
// Object and array patterns flatten to `ParamPatternBinding` paths (field reads and indexes) so
// lowering can answer each bound local with `indexGet` over the parameter value. Supported:
// shorthand `{ a }`, renamed `{ a: b }`, string keys `{ "a-b": c }`, holes `[, b]`, nested
// object/array patterns, and mixed plain/destructured parameter lists. Defaults and rest
// bindings stay unsupported.

#include "parser_internal.hpp"

#include <cstddef>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx {

bool Parser::parse_interpreted_arrow_params(ArrowSignature& signature) {
    while (!fatal_ && !at_punct(")")) {
        if (!parse_interpreted_param(signature)) {
            return false;
        }
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
        if (at_punct(")")) {
            break; // trailing comma of a parameter list
        }
    }
    if (fatal_) {
        return false;
    }
    // The legacy shim fields (`param_pattern` for a sole object pattern, `array_pattern` for a
    // sole array pattern) are still filled when the pattern is one level deep, so existing shims
    // keep reading the shape they know.
    if (signature.params.size() == 1 && !signature.bindings.empty()) {
        bool all_fields = true;
        bool all_indexes = true;
        for (const ParamPatternBinding& binding : signature.bindings) {
            if (binding.param != 0 || binding.path.size() != 1) {
                all_fields = false;
                all_indexes = false;
                break;
            }
            if (binding.path[0].is_index) {
                all_fields = false;
            } else {
                all_indexes = false;
            }
        }
        if (all_fields) {
            for (const ParamPatternBinding& binding : signature.bindings) {
                signature.pattern.push_back(ParamBinding{binding.path[0].field, binding.local});
            }
        } else if (all_indexes) {
            for (const ParamPatternBinding& binding : signature.bindings) {
                signature.array_pattern.push_back(binding.local);
            }
        }
    }
    return true;
}

bool Parser::parse_interpreted_param(ArrowSignature& signature) {
    const std::size_t param = signature.params.size();
    if (at_punct("{") || at_punct("[")) {
        const bool array = at_punct("[");
        if (!parse_binding_pattern(param, {}, signature)) {
            return false;
        }
        TypePtr type;
        if (at_punct(":")) {
            advance(LexMode::Code);
            type = parse_type_expr();
            if (!type) {
                return false;
            }
        }
        signature.params.emplace_back(array ? "[]" : "{}");
        signature.types.push_back(std::move(type));
        return true;
    }
    if (!at_name()) {
        return false;
    }
    const std::string name(cur_.text);
    advance(LexMode::Code);
    TypePtr type;
    if (at_punct(":")) {
        advance(LexMode::Code);
        type = parse_type_expr();
        if (!type) {
            return false;
        }
    }
    signature.params.push_back(name);
    signature.types.push_back(std::move(type));
    signature.bindings.push_back(ParamPatternBinding{param, {}, name});
    return true;
}

bool Parser::parse_binding_pattern(std::size_t param, std::vector<PatternStep> path,
                                   ArrowSignature& signature) {
    if (at_punct("{")) {
        advance(LexMode::Code); // past `{`
        while (!fatal_ && !at_punct("}")) {
            if (at_punct("...")) {
                fail("TESSERA_JSX_SUBSET_LITERAL", "a rest binding is not supported in a parameter",
                     cur_.span, "bind each member separately");
                return false;
            }
            bool identifier_key = false;
            std::string key;
            if (cur_.kind == TokenKind::Identifier || cur_.kind == TokenKind::Keyword ||
                cur_.is_keyword("as") || cur_.is_keyword("type")) {
                identifier_key = at_name();
                key = std::string(cur_.text);
                advance(LexMode::Code);
            } else if (cur_.kind == TokenKind::String) {
                key = cur_.value;
                advance(LexMode::Code);
            } else {
                return false;
            }
            PatternStep step;
            step.field = key;
            if (at_punct(":")) {
                advance(LexMode::Code);
                if (at_punct("{") || at_punct("[")) {
                    std::vector<PatternStep> nested = path;
                    nested.push_back(std::move(step));
                    if (!parse_binding_pattern(param, std::move(nested), signature)) {
                        return false;
                    }
                } else if (at_name()) {
                    std::string local(cur_.text);
                    advance(LexMode::Code);
                    if (at_punct("=")) {
                        fail("TESSERA_JSX_SUBSET_LITERAL",
                             "a default value is not supported in a pattern parameter", cur_.span,
                             "read the member and give it a default in the body");
                        return false;
                    }
                    std::vector<PatternStep> nested = path;
                    nested.push_back(std::move(step));
                    signature.bindings.push_back(
                        ParamPatternBinding{param, std::move(nested), std::move(local)});
                } else {
                    return false;
                }
            } else {
                if (!identifier_key || at_punct("=")) {
                    return false;
                }
                std::vector<PatternStep> nested = path;
                nested.push_back(std::move(step));
                signature.bindings.push_back(ParamPatternBinding{param, std::move(nested), key});
            }
            if (!at_punct(",")) {
                break;
            }
            advance(LexMode::Code);
            if (at_punct("}")) {
                break;
            }
        }
        if (!expect_punct("}", LexMode::Code)) {
            return false;
        }
        return true;
    }
    if (at_punct("[")) {
        advance(LexMode::Code); // past `[`
        std::size_t index = 0;
        while (!fatal_ && !at_punct("]")) {
            if (at_punct(",")) {
                ++index; // an elided element (hole)
                advance(LexMode::Code);
                continue;
            }
            PatternStep step;
            step.is_index = true;
            step.index = index;
            std::vector<PatternStep> nested = path;
            nested.push_back(std::move(step));
            if (at_punct("{") || at_punct("[")) {
                if (!parse_binding_pattern(param, std::move(nested), signature)) {
                    return false;
                }
            } else if (at_name()) {
                std::string local(cur_.text);
                advance(LexMode::Code);
                if (at_punct("=")) {
                    fail("TESSERA_JSX_SUBSET_LITERAL",
                         "a default value is not supported in a pattern parameter", cur_.span,
                         "read the element and give it a default in the body");
                    return false;
                }
                signature.bindings.push_back(
                    ParamPatternBinding{param, std::move(nested), std::move(local)});
            } else {
                return false;
            }
            ++index;
            if (!at_punct(",")) {
                break;
            }
            advance(LexMode::Code);
            if (at_punct("]")) {
                break;
            }
        }
        if (!expect_punct("]", LexMode::Code)) {
            return false;
        }
        return true;
    }
    return false;
}

} // namespace tessera::compiler::jsx
