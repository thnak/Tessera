// SPDX-License-Identifier: MIT

#include "parser_internal.hpp"

#include <algorithm>

namespace tessera::compiler::jsx {

Parser::Parser(std::string_view source, const Limits& limits, const FrontEndOptions& options)
    : limits_(limits),
      map_(source),
      sink_(map_, limits_),
      lexer_(source, sink_, limits_),
      custom_hooks_(options.custom_hooks),
      tier_(options.tier),
      keep_entry_patterns_(options.keep_entry_patterns) {
    if (options.imported_namespaces != nullptr) {
        value_namespaces_ = *options.imported_namespaces;
    }
}

void Parser::advance(LexMode mode) {
    if (cur_.kind == TokenKind::Punct) {
        if (cur_.text == "{") {
            ++brace_depth_;
        } else if (cur_.text == "}" && brace_depth_ > 0) {
            --brace_depth_;
        }
    }
    prev_end_ = cur_.span.end();
    cur_ = lexer_.next(mode);
}

void Parser::advance_template() {
    prev_end_ = cur_.span.end();
    cur_ = lexer_.continue_template(cur_);
}

Parser::Checkpoint Parser::checkpoint() const {
    return Checkpoint{lexer_.mark(), sink_.mark(),  cur_,       prev_end_,
                      brace_depth_,  in_component_, props_name_};
}

void Parser::restore(Checkpoint saved) {
    lexer_.rewind(saved.lexer);
    sink_.rewind(saved.sink);
    cur_ = std::move(saved.cur);
    prev_end_ = saved.prev_end;
    brace_depth_ = saved.brace_depth;
    in_component_ = saved.in_component;
    props_name_ = std::move(saved.props_name);
}

bool Parser::expect_semicolon() {
    if (at_punct(";")) {
        advance(LexMode::Code);
    } else {
        // No automatic semicolon insertion (spec 3.6). The next token still starts something
        // sensible in every caller, so report and keep going.
        report("TESSERA_JSX_PARSE_MISSING_SEMICOLON", "missing `;`", Span{prev_end_, 0},
               "insert `;`");
    }
    return true;
}

bool Parser::finish_node(TypeNode& type) {
    std::uint32_t tallest = 0;
    for (const auto& child : type.children) {
        tallest = std::max(tallest, child->height);
    }
    for (const auto& member : type.members) {
        tallest = std::max(tallest, member.type->height);
    }
    type.height = tallest + 1;
    if (type.height > limits_.max_nesting_depth) {
        fail("TESSERA_JSX_LIMIT_DEPTH",
             "type is deeper than " + std::to_string(limits_.max_nesting_depth) + " levels",
             type.span, "split the type");
        return false;
    }
    return true;
}

TypePtr Parser::parse_type_root() {
    advance(LexMode::Code);
    TypePtr root = parse_type_expr();
    if (!fatal_ && cur_.kind != TokenKind::Eof) {
        fail_unexpected("end of input after the type");
    }
    return fatal_ ? nullptr : std::move(root);
}

ModuleParseResult parse_module(std::string_view source, const Limits& limits,
                               const FrontEndOptions& options) {
    Parser parser(source, limits, options);
    auto root = parser.parse_module_root();
    // #1034: a namespace is resolved while parsing, in declaration order. A name read before its
    // declaration is left as a plain member read, so the file is parsed once more with every
    // namespace it declares already known. Only a file that needs it pays for the second parse.
    NamespaceTable known;
    if (root != nullptr) {
        for (const ValueNamespace& space : root->namespaces) {
            if (root->unresolved_namespace_reads.contains(space.name)) {
                known[space.name] = space.members;
            }
        }
    }
    if (known.empty()) {
        return parser.finish(std::move(root));
    }
    if (options.imported_namespaces != nullptr) {
        known.insert(options.imported_namespaces->begin(), options.imported_namespaces->end());
    }
    for (const ValueNamespace& space : root->namespaces) {
        known.try_emplace(space.name, space.members);
    }
    FrontEndOptions seeded = options;
    seeded.imported_namespaces = &known;
    Parser second(source, limits, seeded);
    auto again = second.parse_module_root();
    return second.finish(std::move(again));
}

void collect_imported_namespaces(const Module& importer, const Module& declaring,
                                 std::string_view import_source, NamespaceTable& table) {
    for (const ModuleItem& item : importer.items) {
        if (item.kind != ItemKind::Import || item.side_effect || item.source != import_source) {
            continue;
        }
        for (const ImportName& name : item.names) {
            const std::string local(name.local());
            if (!importer.unresolved_namespace_reads.contains(local)) {
                continue;
            }
            for (const ValueNamespace& space : declaring.namespaces) {
                if (space.exported && space.name == name.name) {
                    table[local] = space.members;
                }
            }
        }
    }
}

bool reads_imported_namespace(const Module& importer, const ModuleItem& import_item) {
    if (import_item.kind != ItemKind::Import || import_item.side_effect) {
        return false;
    }
    return std::ranges::any_of(import_item.names, [&](const ImportName& name) {
        return importer.unresolved_namespace_reads.contains(std::string(name.local()));
    });
}

TypeParseResult parse_type(std::string_view source, const Limits& limits) {
    Parser parser(source, limits);
    TypePtr root = parser.parse_type_root();
    return parser.finish(std::move(root));
}

void Parser::report(std::string_view code, std::string message, Span span, std::string suggestion) {
    sink_.error(code, std::move(message), span, std::move(suggestion));
}

void Parser::fail(std::string_view code, std::string message, Span span, std::string suggestion) {
    // After the lexer hit a limit it reported it; the parse errors that follow from the missing
    // tokens would only be noise.
    if (!fatal_ && !lexer_.stopped()) {
        report(code, std::move(message), span, std::move(suggestion));
    }
    fatal_ = true;
}

std::string Parser::describe_current() const {
    if (cur_.kind == TokenKind::Eof) {
        return "end of input";
    }
    constexpr std::size_t kMaxShown = 24;
    std::string shown(cur_.text.substr(0, kMaxShown));
    if (cur_.text.size() > kMaxShown) {
        shown += "...";
    }
    return "`" + shown + "`";
}

void Parser::fail_unexpected(std::string_view expected) {
    fail("TESSERA_JSX_PARSE_UNEXPECTED_TOKEN",
         "unexpected " + describe_current() + ", expected " + std::string(expected), cur_.span);
}

bool Parser::expect_punct(std::string_view punctuator, LexMode after) {
    if (fatal_) {
        return false;
    }
    if (!at_punct(punctuator)) {
        fail_unexpected("`" + std::string(punctuator) + "`");
        return false;
    }
    advance(after);
    return true;
}

bool Parser::enter() {
    if (depth_ >= limits_.max_nesting_depth) {
        fail("TESSERA_JSX_LIMIT_DEPTH",
             "nesting is deeper than " + std::to_string(limits_.max_nesting_depth) + " levels",
             cur_.span, "split the expression or the element tree");
        return false;
    }
    ++depth_;
    return true;
}

bool Parser::finish_node(Expr& expr) {
    std::uint32_t tallest = 0;
    for (const auto& operand : expr.operands) {
        tallest = std::max(tallest, operand->height);
    }
    for (const auto& property : expr.properties) {
        tallest = std::max(tallest, property.value->height);
    }
    // ADR-140 section 3.3 (#1798): spreads and computed keys are children too, so a chain of them
    // must count toward the depth bound like any other operand.
    if (expr.spread_base) {
        tallest = std::max(tallest, expr.spread_base->height);
    }
    for (const auto& part : expr.spread_parts) {
        if (part) {
            tallest = std::max(tallest, part->height);
        }
    }
    for (const auto& key : expr.computed_keys) {
        if (key) {
            tallest = std::max(tallest, key->height);
        }
    }
    if (expr.jsx) {
        tallest = std::max(tallest, expr.jsx->height);
    }
    expr.height = tallest + 1;
    if (expr.height > limits_.max_nesting_depth) {
        fail("TESSERA_JSX_LIMIT_DEPTH",
             "expression is deeper than " + std::to_string(limits_.max_nesting_depth) + " levels",
             expr.span, "split the expression");
        return false;
    }
    return true;
}

bool Parser::finish_node(JsxNode& node) {
    std::uint32_t tallest = 0;
    for (const auto& child : node.children) {
        tallest = std::max(tallest, child->height);
    }
    for (const auto& attribute : node.attributes) {
        if (attribute.expr) {
            tallest = std::max(tallest, attribute.expr->height);
        }
    }
    if (node.expr) {
        tallest = std::max(tallest, node.expr->height);
    }
    node.height = tallest + 1;
    if (node.height > limits_.max_nesting_depth) {
        fail("TESSERA_JSX_LIMIT_DEPTH",
             "element tree is deeper than " + std::to_string(limits_.max_nesting_depth) + " levels",
             node.span, "split the element tree");
        return false;
    }
    return true;
}

JsxPtr Parser::parse_jsx_root() {
    advance(LexMode::Code);
    if (!at_punct("<")) {
        fail_unexpected("a JSX element");
        return nullptr;
    }
    JsxPtr root = parse_jsx_element(LexMode::Code);
    if (!fatal_ && cur_.kind != TokenKind::Eof) {
        fail_unexpected("end of input after the element");
    }
    return fatal_ ? nullptr : std::move(root);
}

ExprPtr Parser::parse_expression_root() {
    advance(LexMode::Code);
    ExprPtr root = parse_expr();
    if (!fatal_ && cur_.kind != TokenKind::Eof) {
        fail_unexpected("end of input after the expression");
    }
    return fatal_ ? nullptr : std::move(root);
}

JsxParseResult parse_jsx_element(std::string_view source, const Limits& limits) {
    Parser parser(source, limits);
    JsxPtr root = parser.parse_jsx_root();
    return parser.finish(std::move(root));
}

ExpressionParseResult parse_expression(std::string_view source, const Limits& limits) {
    Parser parser(source, limits);
    ExprPtr root = parser.parse_expression_root();
    return parser.finish(std::move(root));
}

} // namespace tessera::compiler::jsx
