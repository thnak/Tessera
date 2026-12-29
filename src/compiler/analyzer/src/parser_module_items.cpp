// SPDX-License-Identifier: MIT

// Module import lists and top-level constants, split from parser_module.cpp when that file reached
// the 500-line hard limit.

#include "hook_expansion_internal.hpp"
#include "parser_internal.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace tessera::compiler::jsx {
namespace {

// A component name starts uppercase (docs/specs/jsx-subset-v1.md section 6). Used to decide whether
// a `const` is worth trying as an arrow component, so a lowercase helper never pays for the
// attempt.
bool is_component_name(std::string_view name) {
    return !name.empty() && name[0] >= 'A' && name[0] <= 'Z';
}

// Whether `expr` can evaluate to markup, directly, through a condition or list, or from a `return`
// of a block body. It is what makes an uppercase arrow constant a component.
bool yields_jsx(const Expr& expr) {
    const auto any = [&expr](std::size_t from) {
        for (std::size_t i = from; i < expr.operands.size(); ++i) {
            if (expr.operands[i] && yields_jsx(*expr.operands[i])) {
                return true;
            }
        }
        return false;
    };
    switch (expr.kind) {
    case ExprKind::Jsx:
        return true;
    case ExprKind::Conditional:
    case ExprKind::Array:
    case ExprKind::Return:
    case ExprKind::If:
    case ExprKind::Block:
    case ExprKind::Switch:
    case ExprKind::ForOf:
    case ExprKind::Try:
    case ExprKind::Arrow:
        return any(0);
    case ExprKind::Binary:
        return (expr.text == "&&" || expr.text == "||" || expr.text == "??") && any(0);
    case ExprKind::Call: // `items.map((item) => <li />)`: the callee is not an argument
        for (std::size_t i = 1; i < expr.operands.size(); ++i) {
            const Expr* argument = expr.operands[i].get();
            if (argument != nullptr && argument->kind == ExprKind::Arrow && yields_jsx(*argument)) {
                return true;
            }
        }
        return !expr.operands.empty() && expr.operands[0] && yields_jsx(*expr.operands[0]);
    default:
        return false;
    }
}

} // namespace

// `{ A, B as C, }`; an empty list is accepted (`import {} from "x"`).
bool Parser::parse_import_names(ModuleItem& item) {
    if (!expect_punct("{", LexMode::Code)) {
        return false;
    }
    while (!fatal_ && !at_punct("}")) {
        bool type_only = false;
        if (cur_.is_keyword("type")) {
            // TypeScript 4.5 inline `type` modifier (issue #1884): `{ useId, type ReactNode }`.
            // `type` is reserved in the subset, so it can only be the modifier here.
            type_only = true;
            advance(LexMode::Code);
        }
        if (cur_.kind != TokenKind::Identifier) {
            fail_unexpected(type_only ? "an imported name after `type`" : "an imported name");
            return false;
        }
        ImportName name;
        name.name = std::string(cur_.text);
        name.span = cur_.span;
        name.type_only = type_only;
        advance(LexMode::Code);
        if (cur_.is_keyword("as")) {
            advance(LexMode::Code);
            if (cur_.kind != TokenKind::Identifier) {
                fail_unexpected("a local name after `as`");
                return false;
            }
            name.local_name = std::string(cur_.text);
            advance(LexMode::Code);
        }
        item.names.push_back(std::move(name));
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
    }
    if (!fatal_ && !item.names.empty()) {
        bool all_type_only = true;
        for (const ImportName& name : item.names) {
            if (!name.type_only) {
                all_type_only = false;
                break;
            }
        }
        // `import { type A, type B }` is the same type-only edge as `import type { A, B }`.
        item.type_only = item.type_only || all_type_only;
    }
    return expect_punct("}", LexMode::Code);
}

bool Parser::parse_const_item(ModuleItem& item) {
    item.kind = ItemKind::Const;
    advance(LexMode::Code);
    if (!at_name()) {
        fail_unexpected("a constant name");
        return false;
    }
    item.name = std::string(cur_.text);
    item.name_span = cur_.span;
    advance(LexMode::Code);
    if (at_punct(":")) {
        advance(LexMode::Code);
        item.type = parse_type_expr();
        if (!item.type) {
            return false;
        }
    }
    if (!expect_punct("=", LexMode::Code)) {
        return false;
    }
    if (cur_.kind == TokenKind::Identifier && cur_.text == "lazy") {
        return parse_lazy_import(item);
    }
    // ADR-066 item 1: `const Avatar = ({ initials }: Props) => { ... return <div/>; };` is an
    // arrow-function component, the most common spelling in ported code. It is tried first and
    // rewound when it is not one, because the two forms share the `const Name = (` prefix: a
    // component needs a props annotation and a JSX return, and an ordinary arrow has neither.
    // Only an uppercase name is a candidate, so `const format = (v: string) => v;` never pays for
    // the attempt.
    // `memo` around an inline component is identity, as `memo(Component)` is: updates already
    // follow dependencies, so the wrapped function or arrow is the component.
    if (is_component_name(item.name) && cur_.kind == TokenKind::Identifier && cur_.text == "memo") {
        const Checkpoint saved = checkpoint();
        advance(LexMode::Code);
        if (at_punct("(")) {
            advance(LexMode::Code);
            if (cur_.is_keyword("function") || at_punct("(")) {
                return parse_arrow_component(item) && expect_punct(")", LexMode::Code) &&
                       expect_semicolon();
            }
        }
        restore(saved);
    }
    std::optional<Checkpoint> attempted;
    if (is_component_name(item.name) && (at_punct("(") || at_punct("{"))) {
        const Checkpoint saved = checkpoint();
        const std::string name = item.name;
        const Span name_span = item.name_span;
        const bool exported = item.exported;
        if (parse_arrow_component(item)) {
            return true;
        }
        // Not an arrow component: rewind every token, diagnostic and flag the attempt produced and
        // parse the same text as an ordinary constant.
        fatal_ = false;
        attempted = saved;
        restore(std::move(saved));
        TypePtr annotation = std::move(item.type);
        item = ModuleItem{};
        item.type = std::move(annotation);
        item.kind = ItemKind::Const;
        item.name = name;
        item.name_span = name_span;
        item.exported = exported;
        // The checkpoint is after the `=`, so the initializer is next: expecting `=` again here
        // made every uppercase constant that starts with `(` or `{` (`const COLORS = { ... }`)
        // fail.
    }
    item.init = parse_expr();
    if (item.init == nullptr || !finish_const_object(item)) {
        return false;
    }
    if (is_component_name(item.name) && item.init->kind == ExprKind::Arrow &&
        yields_jsx(*item.init)) {
        return reject_arrow_component(item, std::move(attempted));
    }
    record_constant(item);
    // Issue #1884: record the top-level constant shapes the two `typeof` type queries read.
    if (item.type != nullptr && item.type->kind == TypeKind::Name &&
        (item.type->text == "Record" || item.type->text == "Map" ||
         item.type->text == "ReadonlyMap")) {
        const_map_consts_.insert(item.name);
    }
    if (item.init->kind == ExprKind::Array && !item.init->operands.empty()) {
        std::vector<std::string> values;
        bool strings = true;
        for (const ExprPtr& element : item.init->operands) {
            if (!element || element->kind != ExprKind::String) {
                strings = false;
                break;
            }
            values.push_back(element->text);
        }
        if (strings) {
            const_string_arrays_[item.name] = std::move(values);
        }
    }
    return expect_semicolon();
}

namespace {

// Replaces every reference to an earlier constant by its literals. False when `slot` holds anything
// else, so the result of a true fold reads no name at all.
bool fold_constant(ExprPtr& slot, const std::map<std::string, ExprPtr>& known) {
    if (!slot) {
        return false;
    }
    switch (slot->kind) {
    case ExprKind::String:
    case ExprKind::Number:
    case ExprKind::Boolean:
        return true;
    case ExprKind::Identifier: {
        const auto found = known.find(slot->text);
        if (found == known.end()) {
            return false;
        }
        slot = internal::clone_expr(*found->second);
        return true;
    }
    case ExprKind::Object:
        // A plain literal object (`{ id: "a" }`), so a table of rows is a constant too.
        return !slot->spread_base && slot->spread_parts.empty() && slot->computed_keys.empty() &&
               std::all_of(
                   slot->properties.begin(), slot->properties.end(),
                   [&](ObjectProperty& property) { return fold_constant(property.value, known); });
    case ExprKind::Array:
    case ExprKind::Template:
    case ExprKind::Unary:
    case ExprKind::Binary:
    case ExprKind::Conditional:
        return std::all_of(slot->operands.begin(), slot->operands.end(),
                           [&](ExprPtr& operand) { return fold_constant(operand, known); });
    default:
        return false;
    }
}

} // namespace

void Parser::record_constant(ModuleItem& item) {
    ExprPtr folded = internal::clone_expr(*item.init);
    if (fold_constant(folded, constants_)) {
        item.constant = std::move(folded);
        constants_[item.name] = internal::clone_expr(*item.constant);
    }
}

// An uppercase arrow that yields markup but is not a component would otherwise stay a constant and
// vanish from the output with no error.
bool Parser::reject_arrow_component(ModuleItem& item, std::optional<Checkpoint> attempted) {
    const Expr& arrow = *item.init;
    const bool jsx_body = !arrow.arrow_block_body && !arrow.operands.empty() && arrow.operands[0] &&
                          arrow.operands[0]->kind == ExprKind::Jsx;
    // A block body or a single element is a component in shape, so the component parse says what is
    // wrong with it, exactly as for a `function` declaration.
    if (attempted && (arrow.arrow_block_body || jsx_body)) {
        const std::string name = item.name;
        const Span name_span = item.name_span;
        const bool exported = item.exported;
        TypePtr annotation = std::move(item.type);
        restore(std::move(*attempted));
        item = ModuleItem{};
        item.type = std::move(annotation);
        item.name = name;
        item.name_span = name_span;
        item.exported = exported;
        return parse_arrow_component(item);
    }
    if (arrow.arrow_block_body || jsx_body) {
        report("TESSERA_JSX_SUBSET_STATEMENT",
               "an arrow component takes its parameter in parentheses", item.name_span,
               "write `const " + item.name + " = (props: Props) => ...`");
    } else {
        report("TESSERA_JSX_SUBSET_STATEMENT",
               "a component returns one JSX element, not a condition or a list",
               arrow.operands.empty() || !arrow.operands[0] ? item.name_span
                                                            : arrow.operands[0]->span,
               "put it inside an element: `<div>{on ? <A /> : <B />}</div>`");
    }
    return false;
}

} // namespace tessera::compiler::jsx
