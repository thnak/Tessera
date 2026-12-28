// SPDX-License-Identifier: MIT

// What a component returns (jsx-subset-v1.md section 6): one element, or, with `if`, `switch`,
// `?:` or `null`, a choice between elements. A choice becomes one conditional expression under a
// fragment root, so lowering sees ordinary conditional children and the IR has no new form.

#include "hook_expansion_internal.hpp"
#include "parser_internal.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx {
namespace {

bool is_render_value(const Expr& expr) {
    switch (expr.kind) {
    case ExprKind::Jsx:
    case ExprKind::Null:
        return true;
    case ExprKind::Boolean:
        return !expr.boolean;
    case ExprKind::Conditional:
        return expr.operands.size() == 3 && is_render_value(*expr.operands[1]) &&
               is_render_value(*expr.operands[2]);
    case ExprKind::Binary:
        return expr.text == "&&" && expr.operands.size() == 2 && is_render_value(*expr.operands[1]);
    default:
        return false;
    }
}

bool is_hook_call(const Statement& statement) {
    if (!statement.memo_hook.empty()) {
        return true;
    }
    const Expr* init = statement.init.get();
    return init != nullptr && init->kind == ExprKind::Call && !init->operands.empty() &&
           init->operands[0]->kind == ExprKind::Identifier &&
           is_hook_declaration_name(init->operands[0]->text);
}

} // namespace

class ReturnParser {
public:
    explicit ReturnParser(Parser& parser)
        : p_(parser) {}

    // From the first `return`, `if` or `switch` of a body (or an arrow's expression body) through
    // the last return.
    bool run(ModuleItem& item) {
        const std::uint32_t begin = p_.cur_.span.offset;
        while (!p_.fatal_ && !tail_) {
            if (p_.cur_.is_keyword("if")) {
                parse_if();
            } else if (p_.cur_.is_keyword("switch")) {
                parse_switch();
            } else if (p_.cur_.is_keyword("return") || guards_.empty()) {
                tail_ = parse_return();
            } else if (p_.at_punct("}")) {
                p_.fail("TESSERA_JSX_PARSE_MISSING_RETURN",
                        "a component must `return` after its last `if` or `switch`", p_.cur_.span);
            } else if (p_.parse_statement(item) && is_hook_call(item.body.back())) {
                p_.fail("TESSERA_JSX_SUBSET_STATEMENT",
                        "a hook cannot follow a conditional `return`", item.body.back().span,
                        "move the hook above the first `if`");
            }
        }
        return !p_.fatal_ && build(item, begin);
    }

private:
    struct Guard {
        ExprPtr condition;
        ExprPtr value;
    };

    // `return <value>;`, or the value alone for an arrow's expression body.
    ExprPtr parse_return() {
        if (p_.cur_.is_keyword("return")) {
            p_.advance(LexMode::Code);
        }
        const Span at = p_.cur_.span;
        ExprPtr value = p_.parse_expr();
        if (!value) {
            return nullptr;
        }
        if (!is_render_value(*value)) {
            p_.fail("TESSERA_JSX_PARSE_UNEXPECTED_TOKEN", "expected a JSX element after `return`",
                    at);
            return nullptr;
        }
        if (!p_.at_punct(")")) { // the `)` of a `memo(...)` around an arrow component
            p_.expect_semicolon();
        }
        return value;
    }

    // The body of an `if` or `case`: one `return`, with or without braces.
    ExprPtr parse_branch() {
        const bool braced = p_.at_punct("{");
        if (braced) {
            p_.advance(LexMode::Code);
        }
        if (!p_.cur_.is_keyword("return")) {
            p_.fail("TESSERA_JSX_SUBSET_STATEMENT",
                    "a branch of a component's `if` or `switch` is one `return`", p_.cur_.span,
                    "declare values before the `if`");
            return nullptr;
        }
        ExprPtr value = parse_return();
        if (value && braced && !p_.expect_punct("}", LexMode::Code)) {
            return nullptr;
        }
        return value;
    }

    ExprPtr parse_head() {
        p_.advance(LexMode::Code); // past `if` or `switch`
        if (!p_.expect_punct("(", LexMode::Code)) {
            return nullptr;
        }
        ExprPtr head = p_.parse_expr();
        return head && p_.expect_punct(")", LexMode::Code) ? std::move(head) : nullptr;
    }

    void parse_if() {
        while (!p_.fatal_) {
            ExprPtr condition = parse_head();
            ExprPtr value = condition ? parse_branch() : nullptr;
            if (!value) {
                return;
            }
            guards_.push_back({std::move(condition), std::move(value)});
            if (!p_.cur_.is_keyword("else")) {
                return;
            }
            p_.advance(LexMode::Code);
            if (!p_.cur_.is_keyword("if")) {
                tail_ = parse_branch();
                return;
            }
        }
    }

    // `case` labels sharing one `return` are joined with `||`; `default` ends the chain.
    void parse_switch() {
        const std::uint32_t begin = p_.cur_.span.offset;
        ExprPtr subject = parse_head();
        if (!subject || !p_.expect_punct("{", LexMode::Code)) {
            return;
        }
        ExprPtr fallback;
        ExprPtr condition;
        bool is_default = false;
        while (!p_.fatal_ && !p_.at_punct("}")) {
            if (p_.cur_.is_keyword("default")) {
                p_.advance(LexMode::Code);
                is_default = true;
            } else if (p_.cur_.is_keyword("case")) {
                p_.advance(LexMode::Code);
                ExprPtr label = p_.parse_expr();
                if (!label) {
                    return;
                }
                std::vector<ExprPtr> sides;
                sides.push_back(internal::clone_expr(*subject));
                sides.push_back(std::move(label));
                ExprPtr test = p_.make_operator(ExprKind::Binary, begin, "===", std::move(sides));
                if (condition && test) {
                    std::vector<ExprPtr> either;
                    either.push_back(std::move(condition));
                    either.push_back(std::move(test));
                    test = p_.make_operator(ExprKind::Binary, begin, "||", std::move(either));
                }
                condition = std::move(test);
            } else {
                p_.fail_unexpected("`case`, `default` or `}`");
            }
            if (p_.fatal_ || !p_.expect_punct(":", LexMode::Code)) {
                return;
            }
            if (p_.cur_.is_keyword("case") || p_.cur_.is_keyword("default")) {
                continue;
            }
            ExprPtr value = parse_branch();
            if (!value) {
                return;
            }
            if (is_default) {
                fallback = std::move(value);
            } else {
                guards_.push_back({std::move(condition), std::move(value)});
            }
            condition.reset();
            is_default = false;
        }
        if (p_.expect_punct("}", LexMode::Code)) {
            tail_ = std::move(fallback);
        }
    }

    bool build(ModuleItem& item, std::uint32_t begin) {
        ExprPtr value = std::move(tail_);
        for (auto guard = guards_.rbegin(); value && guard != guards_.rend(); ++guard) {
            std::vector<ExprPtr> operands;
            operands.push_back(std::move(guard->condition));
            operands.push_back(std::move(guard->value));
            operands.push_back(std::move(value));
            value = p_.make_operator(ExprKind::Conditional, begin, "?:", std::move(operands));
        }
        if (!value) {
            return false;
        }
        if (guards_.empty() &&
            (value->kind == ExprKind::Null || value->kind == ExprKind::Boolean)) {
            p_.fail("TESSERA_JSX_PARSE_UNEXPECTED_TOKEN", "a component must render something",
                    value->span);
            return false;
        }
        if (value->kind == ExprKind::Jsx) {
            item.returned = std::move(value->jsx);
            return item.returned != nullptr;
        }
        auto container = std::make_unique<JsxNode>();
        container->kind = JsxKind::ExprContainer;
        container->span = value->span;
        container->expr = std::move(value);
        auto fragment = std::make_unique<JsxNode>();
        fragment->kind = JsxKind::Fragment;
        fragment->span = container->span;
        const bool counted = p_.finish_node(*container);
        fragment->children.push_back(std::move(container));
        if (!counted || !p_.finish_node(*fragment)) {
            return false;
        }
        item.returned = std::move(fragment);
        return true;
    }

    Parser& p_;
    std::vector<Guard> guards_;
    ExprPtr tail_;
};

bool Parser::parse_returned_element(ModuleItem& item) {
    return ReturnParser(*this).run(item);
}

} // namespace tessera::compiler::jsx
