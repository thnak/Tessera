// SPDX-License-Identifier: MIT

// The two collection forms of ADR-111: the `for...of` statement of a handler body (item 1) and
// `new Set(...)` (item 4). Split from `parser_primary.cpp`, which sits at the file-size limit.

#include "parser_internal.hpp"

#include <iterator>

namespace tessera::compiler::jsx {

namespace {
constexpr std::string_view kLoopShape =
    "write `for (const item of list) { ... }`: one `const` name, `of` and a list";
}

// `for (const x of <list>) <block>`. The loop variable is one `const` name: no destructuring, no
// `let`, no index, no `in`, and no classic three-part head, because the IR loop walks a list and
// has no counter or accumulator. The body parses at loop depth one, so `break`/`continue` bind
// this loop (issue #1533); a nested loop shadows that binding.
ExprPtr Parser::parse_for_of_statement() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `for`
    if (cur_.is_keyword("await")) {
        // ADR-124 decision 2: `for await` is rejected; the table names it among the async forms
        // that stay outside V1, so it keeps `TESSERA_JSX_SUBSET_ASYNC`, not a parse error.
        fail("TESSERA_JSX_SUBSET_ASYNC",
             "`for await` is not supported: a stream is an `Observable` owned by its subscription",
             cur_.span,
             "use `useObservable` (ADR-050), or loop over a fixed list with `for (const "
             "x of list)`");
        return nullptr;
    }
    if (!expect_punct("(", LexMode::Code)) {
        return nullptr;
    }
    if (script_) {
        // `for (const x of list)` goes on below; every other head is the classic one.
        const Checkpoint saved = checkpoint();
        bool of_head = false;
        if (cur_.is_keyword("const")) {
            advance(LexMode::Code);
            advance(LexMode::Code);
            of_head = cur_.text == "of";
        }
        restore(saved);
        if (!of_head) {
            return parse_script_for(begin);
        }
    }
    if (!cur_.is_keyword("const")) {
        fail("TESSERA_JSX_SUBSET_STATEMENT",
             "a handler loop declares its item with `const`; `let`, `var` and the classic `for "
             "(;;)` "
             "head are not supported",
             cur_.span, std::string(kLoopShape));
        return nullptr;
    }
    advance(LexMode::Code); // past `const`
    // Issue #1533: `for (const [k, v] of Object.entries(m))` is the one destructured head.
    const Span item_span = cur_.span;
    const bool entries = tier_ != Tier::Interpreted && at_punct("[");
    EntryNames names;
    const bool fields = tier_ != Tier::Interpreted && at_punct("{");
    std::vector<std::pair<std::string, std::string>> field_names;
    std::vector<Span> field_spans;
    if (!entries && !fields && cur_.kind != TokenKind::Identifier) {
        fail("TESSERA_JSX_SUBSET_STATEMENT", "a destructured loop item is not supported", cur_.span,
             "name the item and read its fields: `for (const row of rows) { ... row.id ... }`");
        return nullptr;
    }
    ExprPtr loop = make_expr(ExprKind::ForOf, begin);
    if (entries) {
        if (!parse_entry_pattern(names)) {
            return nullptr;
        }
        loop->text = names.key;
    } else if (fields) {
        // The item has no name in the source; its fields are bound at the top of the body.
        if (!parse_object_binding(field_names, field_spans)) {
            return nullptr;
        }
        loop->text = "tsr_row" + std::to_string(loop_depth_);
    } else {
        loop->text = std::string(cur_.text);
        advance(LexMode::Code);
    }
    if (cur_.kind != TokenKind::Identifier || cur_.text != "of") {
        fail("TESSERA_JSX_SUBSET_STATEMENT",
             "`for...in` and a loop head without `of` are not supported", cur_.span,
             std::string(kLoopShape));
        return nullptr;
    }
    advance(LexMode::Code); // past `of`
    ExprPtr source = parse_expr();
    if (!source || !expect_punct(")", LexMode::Code)) {
        return nullptr;
    }
    // The source analysis keeps `of m` and `of m.entries()` as written and only declares the value.
    const bool as_written = entries && keep_entry_patterns_ && !is_object_entries(*source) &&
                            (is_plain_reference(*source) || is_entries_method(*source));
    if (entries && !as_written && !as_object_entries(source)) {
        fail("TESSERA_JSX_SUBSET_STATEMENT",
             "a `[key, value]` loop item is read from a map: `Object.entries(m)`, `m` or "
             "`m.entries()`",
             item_span,
             "name the item and read its fields: `for (const row of rows) { ... row.id ... }`");
        return nullptr;
    }
    const LoopScope loop_scope(*this);
    ExprPtr body = parse_branch_block();
    if (!body ||
        (entries && !as_written && !bind_loop_entry(*source, *body, names, item_span.offset))) {
        return nullptr;
    }
    if (as_written && !names.value.empty()) {
        ExprPtr value = make_expr(ExprKind::Const, item_span.offset);
        value->text = names.value;
        value->span = Span{item_span.offset, source->span.offset - item_span.offset};
        if (!finish_node(*value)) {
            return nullptr;
        }
        body->operands.insert(body->operands.begin(), std::move(value));
    }
    if (fields) {
        auto item = std::make_unique<Expr>();
        item->kind = ExprKind::Identifier;
        item->text = loop->text;
        item->span = item_span;
        std::vector<ExprPtr> statements;
        if (!finish_node(*item) || !append_field_consts(keep_entry_patterns_ ? nullptr : item.get(),
                                                        field_names, field_spans, statements)) {
            return nullptr;
        }
        body->operands.insert(body->operands.begin(), std::make_move_iterator(statements.begin()),
                              std::make_move_iterator(statements.end()));
    }
    loop->operands.push_back(std::move(source));
    loop->operands.push_back(std::move(body));
    return finish_node(*loop) ? std::move(loop) : nullptr;
}

// `new Set()` / `new Set(list)` is the only `new`. It is a call node whose `boolean` is set, so the
// lowering can tell it from a call of a function named `Set`; the set itself is a list of unique
// members (`Set<T>` parses to `T[]`).
ExprPtr Parser::parse_new_expression() {
    const std::uint32_t begin = cur_.span.offset;
    const Span new_span = cur_.span;
    advance(LexMode::Code); // past `new`
    if (cur_.kind == TokenKind::Identifier && cur_.text == "Promise") {
        // ADR-124 decision 2 and 9: `new Promise` creates a promise with no owner. The row names
        // `TESSERA_JSX_SUBSET_ASYNC` specifically, not the generic `new` rejection.
        fail("TESSERA_JSX_SUBSET_ASYNC",
             "`new Promise` is not supported: a promise with no owner has no lifetime rule",
             new_span,
             "return a `Task<T>` from a `bind::` method, or call an async service method and "
             "`await` it");
        return nullptr;
    }
    if (cur_.kind == TokenKind::Identifier && cur_.text == "WeakMap") {
        fail("TESSERA_JSX_TYPE_MAP", "`new WeakMap` has no map form", cur_.span,
             "use `Record<string, T>` or `new Map()` (ADR-111 item 4)");
        return nullptr;
    }
    if (script_ && cur_.kind == TokenKind::Identifier && cur_.text == "Error") {
        return parse_postfix(); // `new Error(text)` is the call `Error(text)`
    }
    // ADR-140 section 3.3 (#1798): the interpreted tier also has `new Date(...)` and
    // `new Intl.NumberFormat(...)` / `new Intl.DateTimeFormat(...)` with any number of arguments.
    if (tier_ == Tier::Interpreted && cur_.kind == TokenKind::Identifier &&
        (cur_.text == "Date" || cur_.text == "Intl")) {
        ExprPtr callee = make_expr(ExprKind::Identifier, cur_.span.offset);
        callee->text = std::string(cur_.text);
        callee->span = cur_.span;
        advance(LexMode::Code);
        if (callee->text == "Intl") {
            if (!at_punct(".")) {
                fail_unexpected("`.` after `Intl`");
                return nullptr;
            }
            advance(LexMode::Code);
            if (cur_.kind != TokenKind::Identifier ||
                (cur_.text != "NumberFormat" && cur_.text != "DateTimeFormat")) {
                fail("TESSERA_JSX_SUBSET_CLASS",
                     "only `new Intl.NumberFormat(...)` and `new Intl.DateTimeFormat(...)` are "
                     "supported",
                     cur_.span);
                return nullptr;
            }
            std::vector<ExprPtr> operands;
            operands.push_back(std::move(callee));
            ExprPtr member = make_expr(ExprKind::Member, cur_.span.offset);
            member->text = std::string(cur_.text);
            member->span = cur_.span;
            advance(LexMode::Code);
            member->operands = std::move(operands);
            if (!finish_node(*member)) {
                return nullptr;
            }
            callee = std::move(member);
        }
        if (!expect_punct("(", LexMode::Code)) {
            return nullptr;
        }
        ExprPtr call = make_expr(ExprKind::Call, begin);
        call->boolean = true;
        call->operands.push_back(std::move(callee));
        while (!fatal_ && !at_punct(")")) {
            ExprPtr argument = parse_expr();
            if (!argument) {
                return nullptr;
            }
            call->operands.push_back(std::move(argument));
            if (!at_punct(",")) {
                break;
            }
            advance(LexMode::Code);
        }
        if (!expect_punct(")", LexMode::Code)) {
            return nullptr;
        }
        return finish_node(*call) ? std::move(call) : nullptr;
    }
    if (cur_.kind != TokenKind::Identifier || (cur_.text != "Set" && cur_.text != "Map")) {
        fail("TESSERA_JSX_SUBSET_CLASS", "`new` is not supported", new_span,
             "use function components; the one `new` form is `new Set(list)`, a unique list");
        return nullptr;
    }
    ExprPtr callee = make_expr(ExprKind::Identifier, cur_.span.offset);
    callee->text = std::string(cur_.text);
    callee->span = cur_.span;
    advance(LexMode::Code);
    if (!expect_punct("(", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr call = make_expr(ExprKind::Call, begin);
    call->boolean = true;
    call->operands.push_back(std::move(callee));
    if (!at_punct(")")) {
        ExprPtr argument = parse_expr();
        if (!argument) {
            return nullptr;
        }
        call->operands.push_back(std::move(argument));
    }
    if (!expect_punct(")", LexMode::Code)) {
        return nullptr;
    }
    return finish_node(*call) ? std::move(call) : nullptr;
}

} // namespace tessera::compiler::jsx
