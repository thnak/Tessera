// SPDX-License-Identifier: MIT

// Compiled-tier `Object.entries(m)` (issue #1533, ADR-111 follow-up). There is no pair type, so
// the two shapes that destructure an entry become the key walk the IR already has:
//
//   for (const [k, v] of Object.entries(m)) body   ->  for (const k of Object.keys(m)) {
//                                                        const v = m[k]; body }
//   Object.entries(m).map(([k, v], i) => value)    ->  Object.keys(m).map((k, i) => value)
//                                                        with every read of `v` replaced by `m[k]`
//
// The map must be a plain reference, because it is read once per use. Every other
// `Object.entries` form is left for lowering to reject. The source analysis
// (`keep_entry_patterns`) keeps the `.map` pattern as written, so every name stays findable.

#include "hook_expansion_internal.hpp"
#include "parser_internal.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx {
namespace {

constexpr std::string_view kEntryShape =
    "write `for (const [key, value] of Object.entries(map))` or "
    "`Object.entries(map).map(([key, value]) => ...)`";

bool is_reference(const Expr& expr) {
    if (expr.kind == ExprKind::Identifier) {
        return true;
    }
    return expr.kind == ExprKind::Member && expr.text != "[]" && expr.operands.size() == 1 &&
           expr.operands[0] && is_reference(*expr.operands[0]);
}

bool binds(const JsxNode& node, const EntryNames& names);

// Whether anything under `expr` declares one of the two entry names again. The substitution does
// not model shadowing, so such a body is refused instead of rewritten wrongly.
bool binds(const Expr& expr, const EntryNames& names) {
    const auto entry = [&](const std::string& name) {
        return !name.empty() && (name == names.key || name == names.value);
    };
    if ((expr.kind == ExprKind::Const || expr.kind == ExprKind::ForOf) && entry(expr.text)) {
        return true;
    }
    if (expr.kind == ExprKind::Arrow) {
        for (const std::string& param : expr.params) {
            if (entry(param)) {
                return true;
            }
        }
        for (const ParamPatternBinding& binding : expr.param_bindings) {
            if (entry(binding.local)) {
                return true;
            }
        }
    }
    const auto inside = [&](const ExprPtr& child) { return child && binds(*child, names); };
    for (const ExprPtr& operand : expr.operands) {
        if (inside(operand)) {
            return true;
        }
    }
    for (const ObjectProperty& property : expr.properties) {
        if (inside(property.value)) {
            return true;
        }
    }
    for (const ExprPtr& part : expr.spread_parts) {
        if (inside(part)) {
            return true;
        }
    }
    for (const ExprPtr& key : expr.computed_keys) {
        if (inside(key)) {
            return true;
        }
    }
    return inside(expr.spread_base) || (expr.jsx && binds(*expr.jsx, names));
}

bool binds(const JsxNode& node, const EntryNames& names) {
    for (const JsxAttribute& attribute : node.attributes) {
        if (attribute.expr && binds(*attribute.expr, names)) {
            return true;
        }
    }
    if (node.expr && binds(*node.expr, names)) {
        return true;
    }
    for (const JsxPtr& child : node.children) {
        if (child && binds(*child, names)) {
            return true;
        }
    }
    return false;
}

// The key and value locals of a `[key]` or `[key, value]` pattern on parameter 0; false for any
// other pattern (nested, a hole before the value, a third element, an object pattern).
bool entry_names(const std::vector<ParamPatternBinding>& bindings, EntryNames& names) {
    for (const ParamPatternBinding& binding : bindings) {
        if (binding.param != 0) {
            continue;
        }
        if (binding.path.size() != 1 || !binding.path[0].is_index || binding.path[0].index > 1) {
            return false;
        }
        (binding.path[0].index == 0 ? names.key : names.value) = binding.local;
    }
    return !names.key.empty();
}

ExprPtr entry_read(const Expr& map, const EntryNames& names) {
    auto key = std::make_unique<Expr>();
    key->kind = ExprKind::Identifier;
    key->text = names.key;
    key->span = names.key_span;
    auto read = std::make_unique<Expr>();
    read->kind = ExprKind::Member;
    read->text = "[]";
    read->span = map.span;
    read->operands.push_back(internal::clone_expr(map));
    read->operands.push_back(std::move(key));
    return read;
}

} // namespace

bool is_object_entries(const Expr& expr) {
    if (expr.kind != ExprKind::Call || expr.operands.size() != 2 || !expr.operands[0] ||
        !expr.operands[1] || !is_reference(*expr.operands[1])) {
        return false;
    }
    const Expr& callee = *expr.operands[0];
    return callee.kind == ExprKind::Member && callee.text == "entries" &&
           callee.operands.size() == 1 && callee.operands[0] &&
           callee.operands[0]->kind == ExprKind::Identifier && callee.operands[0]->text == "Object";
}

bool is_entries_method(const Expr& expr) {
    if (expr.kind != ExprKind::Call || expr.operands.size() != 1 || !expr.operands[0]) {
        return false;
    }
    const Expr& callee = *expr.operands[0];
    return callee.kind == ExprKind::Member && callee.text == "entries" &&
           callee.operands.size() == 1 && callee.operands[0] &&
           is_plain_reference(*callee.operands[0]) &&
           !(callee.operands[0]->kind == ExprKind::Identifier &&
             callee.operands[0]->text == "Object");
}

// A map iterates as its entries, so `m` and `m.entries()` are `Object.entries(m)`.
bool Parser::as_object_entries(ExprPtr& source) {
    ExprPtr map;
    if (is_entries_method(*source)) {
        map = std::move(source->operands[0]->operands[0]);
    } else if (is_plain_reference(*source)) {
        map = std::move(source);
    } else {
        return is_object_entries(*source);
    }
    const Span span = map->span;
    ExprPtr object = make_expr(ExprKind::Identifier, span.offset);
    object->text = "Object";
    object->span = span;
    ExprPtr callee = make_expr(ExprKind::Member, span.offset);
    callee->text = "entries";
    callee->span = span;
    callee->operands.push_back(std::move(object));
    source = make_expr(ExprKind::Call, span.offset);
    source->span = span;
    const bool callee_ok = finish_node(*callee);
    source->operands.push_back(std::move(callee));
    source->operands.push_back(std::move(map));
    return callee_ok && finish_node(*source);
}

// Records a `.filter` over entries so the next call of the chain takes the pattern too. It lowers
// to the keys, so it may only be followed by a call that says so or by the count.
bool Parser::keep_entry_chain(const Expr& call) {
    const Expr* map = std::exchange(filtered_entries_map_, nullptr);
    if (map == nullptr) {
        return true;
    }
    bool continues = false;
    if (at_punct(".")) {
        Checkpoint saved = checkpoint();
        advance(LexMode::Code);
        continues = cur_.text == "map" || cur_.text == "filter" || cur_.text == "length";
        restore(std::move(saved));
    }
    if (!continues) {
        fail("TESSERA_JSX_SUBSET_LITERAL",
             "a filtered entry list has no pair value: follow it with `.map`, `.filter` or "
             "`.length`",
             call.span, "map each `[key, value]` to the value you need");
        return false;
    }
    entry_chains_.emplace(&call, map);
    return true;
}

bool Parser::parse_entry_pattern(EntryNames& names) {
    const Span span = cur_.span;
    // `[`, then the key: its span is where the synthesized key reads point.
    const Checkpoint saved = checkpoint();
    advance(LexMode::Code);
    names.key_span = cur_.span;
    restore(saved);
    ArrowSignature signature;
    if (!parse_binding_pattern(0, {}, signature) || !entry_names(signature.bindings, names)) {
        if (!fatal_) {
            fail("TESSERA_JSX_SUBSET_STATEMENT",
                 "a destructured loop item is `[key, value]` over `Object.entries`; for the values "
                 "alone, loop over `Object.values`",
                 span, std::string(kEntryShape));
        }
        return false;
    }
    return true;
}

// `Object.entries(m)` becomes `Object.keys(m)`, and `const v = m[k]` opens the loop body.
bool Parser::bind_loop_entry(Expr& source, Expr& body, const EntryNames& names,
                             std::uint32_t pattern_begin) {
    source.operands[0]->text = "keys";
    if (names.value.empty()) {
        return true;
    }
    ExprPtr read = entry_read(*source.operands[1], names);
    if (!finish_node(*read->operands[1]) || !finish_node(*read)) {
        return false;
    }
    auto bound = std::make_unique<Expr>();
    bound->kind = ExprKind::Const;
    bound->text = names.value;
    // The declaration covers the pattern, where the value's name is written.
    bound->span = Span{pattern_begin, source.span.offset - pattern_begin};
    bound->operands.push_back(std::move(read));
    if (!finish_node(*bound)) {
        return false;
    }
    body.operands.insert(body.operands.begin(), std::move(bound));
    return true;
}

// `operands` are those of a `.map` call: the callee and the arguments. Rewrites the entry form in
// place; any other shape is left as it is.
bool Parser::rewrite_entries_map(std::vector<ExprPtr>& operands) {
    // Whether this call continues a chain whose elements are entries: `.filter` keeps them.
    const bool filter = !operands.empty() && operands[0] && operands[0]->text == "filter";
    if (operands.size() != 2 || !operands[0] || !operands[1] ||
        operands[1]->kind != ExprKind::Arrow || operands[1]->param_bindings.empty()) {
        return true;
    }
    Expr& arrow = *operands[1];
    EntryNames names;
    const bool shape =
        !arrow.arrow_block_body && !arrow.is_async && arrow.operands.size() == 1 &&
        arrow.operands[0] && !arrow.params.empty() && arrow.params.size() <= 2 &&
        arrow.params[0] == "[]" &&
        (arrow.params.size() == 1 || (arrow.params[1] != "[]" && arrow.params[1] != "{}")) &&
        entry_names(arrow.param_bindings, names);
    if (!shape) {
        fail("TESSERA_JSX_SUBSET_LITERAL",
             "an entry callback is `([key, value], index?) => <expression>`; for the values alone, "
             "map `Object.values`",
             arrow.span, std::string(kEntryShape));
        return false;
    }
    if (binds(*arrow.operands[0], names)) {
        fail("TESSERA_JSX_SUBSET_LITERAL",
             "an inner local or parameter reuses a name of the destructured entry", arrow.span,
             "rename the inner one");
        return false;
    }
    if (keep_entry_patterns_) {
        if (filter) {
            filtered_entries_map_ = operands[0]->operands[0].get(); // the chain goes on
        }
        return true;
    }
    ExprPtr& entries = operands[0]->operands[0];
    const auto chained = entry_chains_.find(entries.get());
    const Expr* map = nullptr;
    if (chained != entry_chains_.end()) {
        map = chained->second;
    } else {
        if (!as_object_entries(entries)) {
            return false;
        }
        entries->operands[0]->text = "keys";
        map = entries->operands[1].get();
    }
    if (filter) {
        filtered_entries_map_ = map;
    }
    if (!names.value.empty()) {
        // The key read keeps the arrow's span: the substitution restamps only the outer read.
        names.key_span = arrow.span;
        ExprPtr read = entry_read(*map, names);
        if (!finish_node(*read->operands[1]) || !finish_node(*read)) {
            return false;
        }
        internal::Substitutions subs;
        subs.values.emplace(names.value, std::move(read));
        std::vector<Span> whole_value_uses;
        internal::substitute(arrow.operands[0], subs, whole_value_uses);
    }
    arrow.params[0] = names.key;
    arrow.param_bindings.clear();
    arrow.array_pattern.clear();
    arrow.param_pattern.clear();
    return true;
}

} // namespace tessera::compiler::jsx
