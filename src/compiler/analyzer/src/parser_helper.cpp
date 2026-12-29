// SPDX-License-Identifier: MIT

// The body of a compiled-tier module helper (ADR-128). Split from parser_component.cpp, which is at
// the file size limit.

#include "parser_internal.hpp"

#include <utility>

namespace tessera::compiler::jsx {

// The caller has consumed the body's `{`. A body the statement grammar cannot read must not stop
// the rest of the file from parsing: the failure is kept on the item, the braces are skipped, and
// the helper expansion reports it under its own code.
bool Parser::parse_compiled_helper_body(ModuleItem& item) {
    if (item.type && item.type->kind == TypeKind::Predicate) {
        return skip_body();
    }
    const Checkpoint saved = checkpoint();
    const std::size_t before = sink_.diagnostics().size();
    std::vector<ExprPtr> statements;
    if (parse_statement_list(statements) && expect_punct("}", LexMode::Code)) {
        // A write is what makes a helper impure, so it is reported under that code.
        for (std::size_t i = before; i < sink_.diagnostics().size(); ++i) {
            const Diagnostic& found = sink_.diagnostics()[i];
            if (found.code == "TESSERA_JSX_SUBSET_MUTATION" ||
                found.code == "TESSERA_JSX_SUBSET_ARRAY_METHOD") {
                item.helper_error = found.message;
                item.helper_error_span = found.span.span;
                item.helper_impure = true;
                sink_.rewind(saved.sink);
                return true;
            }
        }
        ExprPtr block = make_expr(ExprKind::Block, item.name_span.offset);
        block->operands = std::move(statements);
        block->span = span_from(item.name_span.offset);
        item.helper_body = std::move(block);
        return true;
    }
    if (lexer_.stopped()) {
        return false; // a limit: nothing after it can be read
    }
    std::string message = "the body cannot be read";
    Span span = item.name_span;
    if (sink_.diagnostics().size() > before) {
        const Diagnostic& first = sink_.diagnostics()[before];
        message = first.message;
        span = first.span.span;
    }
    restore(saved);
    fatal_ = false;
    item.helper_error = std::move(message);
    item.helper_error_span = span;
    return skip_body();
}

// Skips to past the `}` that closes an already opened body.
bool Parser::skip_body() {
    int depth = 1;
    while (!fatal_ && depth > 0) {
        if (cur_.kind == TokenKind::Eof) {
            fail_unexpected("`}`");
            return false;
        }
        if (at_punct("{")) {
            ++depth;
        } else if (at_punct("}")) {
            --depth;
        }
        advance(LexMode::Code);
    }
    return !fatal_;
}

} // namespace tessera::compiler::jsx
