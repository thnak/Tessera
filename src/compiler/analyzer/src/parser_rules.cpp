// SPDX-License-Identifier: MIT

// Rules that can be decided from syntax alone while parsing: the list-loop form
// (docs/specs/jsx-subset-v1.md section 10.5), array methods (section 12), and the attribute rules
// of section 10.2 and 10.3 that need no component or type information. Rules that need
// declarations (event handler types, `ref` targets, where `key` is allowed) belong to the analyzer.

#include "parser_internal.hpp"

namespace tessera::compiler::jsx {
namespace {

bool is_reference_spread(const Expr& source) {
    return source.kind == ExprKind::Identifier || source.kind == ExprKind::Member;
}

const Expr* spread_base_name(const Expr& source) {
    if (source.kind == ExprKind::Identifier) {
        return &source;
    }
    if (source.kind == ExprKind::Member && !source.operands.empty() && source.operands[0]) {
        return spread_base_name(*source.operands[0]);
    }
    return nullptr;
}

bool is_rejected_array_method(std::string_view name) {
    // ADR-066 item 3 removed `filter` and `slice` from this list: both are pure and total, so they
    // lower to the `listFilter` and `listSlice` IR kinds. Issue #1625 removed `sort`, which lowers
    // to `listSort` and returns a new list instead of mutating its receiver. Issue #1533 removed
    // `reduce`, which lowers to `listReduce` with a required initial value (the value form of
    // `.map` stays in the render-loop check below). `includes` left it too: it is the total string
    // form `s.includes(part)` (ADR-100), and the list form is the same call with the list as
    // receiver (ADR-111). The rest stay rejected, because each either mutates its receiver or has
    // no total result type in v1.
    static constexpr std::string_view kMethods[] = {
        "reduceRight", "forEach", "splice",  "reverse", "concat", "find",
        "some",        "every",   "flat",    "flatMap", "push",   "pop",
        "shift",       "unshift", "indexOf", "join",    "fill",   "at",
    };
    for (const auto method : kMethods) {
        if (name == method) {
            return true;
        }
    }
    return false;
}

// ADR-140 section 3.3 (#1798): the array methods the interpreted-tier standard library adds. The
// mutating methods (`pop`, `shift`, `unshift`, `fill`, `reverse`, `splice`) and `forEach`/
// `reduceRight` stay rejected.
bool is_interpreted_array_method(std::string_view name) {
    static constexpr std::string_view kMethods[] = {
        "concat", "find",    "some", "every", "flat",    "flatMap",
        "push",   "indexOf", "join", "at",    "forEach", "reduceRight",
    };
    for (const auto method : kMethods) {
        if (name == method) {
            return true;
        }
    }
    return false;
}

// ADR-090: the browser timing and animation entry points Tessera does not have. The message names
// the replacement, so an author porting a web component is not left with a generic error.
bool is_timing_function(std::string_view name) {
    return name == "requestAnimationFrame" || name == "cancelAnimationFrame" ||
           name == "requestIdleCallback" || name == "cancelIdleCallback";
}

// A CSS `<dashed-ident>` custom property key (`--x`). A custom property cannot be written as a
// bare object key (JavaScript idents have no `-`), so a quoted dashed key is the only spelling.
bool is_custom_property_key(const std::string& key) {
    if (key.size() <= 2 || key[0] != '-' || key[1] != '-') {
        return false;
    }
    for (const char c : key.substr(2)) {
        const bool ident = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ident) {
            return false;
        }
    }
    return true;
}

bool is_window_object(const Expr& expr) {
    return expr.kind == ExprKind::Identifier &&
           (expr.text == "window" || expr.text == "globalThis" || expr.text == "self");
}

bool has_key_attribute(const JsxNode& element) {
    for (const auto& attribute : element.attributes) {
        if (attribute.name == "key" && attribute.kind != JsxAttrKind::Flag) {
            return true;
        }
    }
    return false;
}

} // namespace

// `call` is a freshly built Call whose callee may be `receiver.method`.
void Parser::check_call_rules(const Expr& call) {
    if (call.operands.empty() || script_) {
        return;
    }
    const Expr& callee_expr = *call.operands[0];
    const bool bare_timing =
        callee_expr.kind == ExprKind::Identifier && is_timing_function(callee_expr.text);
    const bool window_timing =
        callee_expr.kind == ExprKind::Member && !callee_expr.operands.empty() &&
        is_window_object(*callee_expr.operands[0]) && is_timing_function(callee_expr.text);
    if (bare_timing || window_timing) {
        report("TESSERA_REACT_TIMING_API",
               "`" + callee_expr.text +
                   "` is not available: Tessera has no per-frame callback (ADR-090)",
               call.span,
               "use a CSS `transition` or `@keyframes`, `useAnimatedValue`, `startViewTransition`, "
               "or a custom native element for per-frame drawing");
        return;
    }
    if (callee_expr.kind != ExprKind::Member) {
        return;
    }
    const Expr& callee = callee_expr;
    const std::string& method = callee.text;
    // ADR-140 section 2: `Array.isArray(value)` is the array narrowing predicate, a dynamic
    // feature of the interpreted tier only.
    if (method == "isArray" && callee.operands.size() == 1 && callee.operands[0] &&
        callee.operands[0]->kind == ExprKind::Identifier && callee.operands[0]->text == "Array") {
        if (tier_ == Tier::Compiled) {
            report("TESSERA_TIER_DYNAMIC_ARRAY_IS_ARRAY",
                   "`Array.isArray` is a dynamic feature and is interpreted tier only", call.span,
                   "compile the unit for the interpreted tier (ADR-140)");
        } else {
            note_dynamic("array-is-array");
        }
        return;
    }
    // A call on a `useService` binding is a service method, whatever its name (`nav.push`): the
    // rules pass checks it against the project manifest.
    if (!callee.operands.empty() && callee.operands[0]->kind == ExprKind::Identifier &&
        service_bindings_.count(callee.operands[0]->text) != 0) {
        return;
    }
    if (method == "animate" || method == "getAnimations") {
        report("TESSERA_REACT_WEB_ANIMATIONS_API",
               "`." + method +
                   "(...)` is not available: Tessera has no Web Animations API (ADR-090)",
               call.span,
               "use a CSS `transition` or `@keyframes`, or `useAnimatedValue` with `.set(v, { "
               "animate })`");
        return;
    }
    // Issue #1533: a `forEach` that is a whole statement becomes a `for...of` loop
    // (parser_handler_sugar.cpp); anywhere else it stays rejected.
    if (method == "forEach" && tier_ != Tier::Interpreted && call.span.offset == statement_begin_ &&
        is_for_each_statement(call)) {
        return;
    }
    if (is_rejected_array_method(method)) {
        // ADR-140 section 3.3 (#1798): the interpreted tier accepts the non-mutating methods plus
        // `push` on a local copy; the compiled tier keeps the subset rejection.
        if (tier_ == Tier::Interpreted && is_interpreted_array_method(method)) {
            note_dynamic("stdlib");
            return;
        }
        report("TESSERA_JSX_SUBSET_ARRAY_METHOD",
               "array method `." + method +
                   "` is not supported; `.map`, `.filter`, `.reduce`, `.slice`, `.sort` and "
                   "`.findIndex` are",
               call.span, "compute the list into a local, or do it in developer C++");
        return;
    }
    if (method != "map") {
        return;
    }
    // Issue #1533: `.map` has two forms. A JSX element body is the render loop (subset 10.5) and
    // keeps the key rule below; a pure value-expression body is the `listMap` value form and is
    // accepted here, with its arity and purity checked at lowering (the same single-expression
    // arrow rule a filter predicate follows). Anything else (a block body, a non-arrow callback)
    // is the render-loop shape error.
    const auto shape_error = [&](const std::string& why) {
        report("TESSERA_JSX_SUBSET_CALL", "`.map` " + why, call.span,
               "write `list.map((item, index) => (<Row key={item.id} />))` in render position, "
               "or `list.map(item => <value>)` in a value position");
    };
    const bool one_callback =
        call.operands.size() == 2 && call.operands[1] && call.operands[1]->kind == ExprKind::Arrow;
    if (!one_callback) {
        shape_error("takes exactly one arrow function");
        return;
    }
    const Expr& arrow = *call.operands[1];
    const bool element_body = !arrow.arrow_block_body && arrow.operands.size() == 1 &&
                              arrow.operands[0] && arrow.operands[0]->kind == ExprKind::Jsx &&
                              arrow.operands[0]->jsx != nullptr &&
                              arrow.operands[0]->jsx->kind == JsxKind::Element;
    if (!element_body) {
        // The value form: a single-expression pure arrow. Its parameter count (one or two) and
        // its body's purity are lowering's named diagnostics, as for a filter predicate.
        return;
    }
    if (arrow.params.empty() || arrow.params.size() > 2) {
        shape_error("callback takes one or two parameters (item, optional index)");
        return;
    }
    if (!has_key_attribute(*arrow.operands[0]->jsx)) {
        report("TESSERA_REACT_LIST_KEY", "the element returned by `.map` needs a `key` attribute",
               arrow.operands[0]->span, "add `key={item.id}`");
    }
}

void Parser::check_attribute_rules(const JsxAttribute& attribute) {
    if (attribute.kind == JsxAttrKind::Spread) {
        // Issue #1884: spread is allowed for the props parameter, an object literal, or an
        // identifier/member reference that lowering resolves to a record type; a CSS module's
        // class map is never a record and stays refused here (spec 10.2). Outside a component
        // there is no props name and the rule is not applied.
        if (!in_component_) {
            return;
        }
        const Expr& source = *attribute.expr;
        const bool props = source.kind == ExprKind::Identifier && source.text == props_name_;
        const bool reference = is_reference_spread(source);
        const Expr* base = reference ? spread_base_name(source) : nullptr;
        const bool css_module = base != nullptr && css_module_names_.contains(base->text);
        const bool forms_spread = forms_hook_seen_ && (source.kind == ExprKind::Call ||
                                                       source.kind == ExprKind::Identifier);
        if (css_module) {
            report("TESSERA_JSX_SUBSET_SPREAD",
                   "spread is only allowed for the props parameter, an object literal or a "
                   "record reference",
                   attribute.span, "write the class read out, for example `styles.card`");
        } else if (!props && source.kind != ExprKind::Object && !reference && !forms_spread) {
            report("TESSERA_JSX_SUBSET_SPREAD",
                   "spread is only allowed for the props parameter, an object literal or a "
                   "record reference",
                   attribute.span,
                   "spread `props`, an object literal, or a value of a declared "
                   "record type");
        }
        return;
    }
    if (attribute.name != "style") {
        return;
    }
    const auto dynamic = [&](const std::string& why) {
        report("TESSERA_JSX_SUBSET_STYLE_DYNAMIC", "`style` " + why, attribute.span,
               "write an inline object literal with identifier keys, for example "
               "`style={{ width: 10 }}`; to share one state or prop value with a stylesheet "
               "write it as a custom property, `style={{ \"--w\": width }}`, and read it with "
               "`width: var(--w)` (ADR-113)");
    };
    if (attribute.kind != JsxAttrKind::Expression || attribute.expr->kind != ExprKind::Object) {
        dynamic("must be an inline object literal");
        return;
    }
    for (const auto& property : attribute.expr->properties) {
        // A `--x` custom property is only writable as a quoted key (a bare key cannot contain
        // `-`), so it is the one legal string key in `style` (subset 10.3).
        if (property.key_is_string && !is_custom_property_key(property.key)) {
            dynamic("keys must be identifiers in camelCase, or `--name` custom properties");
            return;
        }
    }
}

} // namespace tessera::compiler::jsx
