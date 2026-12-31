// SPDX-License-Identifier: MIT

// The `fetch` shim's accepted form (ADR-075 section 2, issue #1525): a URL rooted at a base URL the
// project declares, a small literal `init`, and a first `.then` that reads the body with a written
// type. Anything else is `TESSERA_JSX_FETCH_FORM` naming the form, never a silent difference from
// the browser.

#include "expr_walk.hpp"
#include "fetch_chain.hpp"

#include <algorithm>
#include <string>
#include <string_view>

namespace tessera::compiler::rules::arrow_detail {
namespace {

using jsx::Expr;
using jsx::ExprKind;

constexpr std::string_view kForm = "TESSERA_JSX_FETCH_FORM";

constexpr std::string_view kShape =
    "write `fetch(url).then(r => r.json<T>()).then(value => ...).catch(e => ...)`, or use a "
    "`useService` method";

bool report(Context& ctx, std::string message, jsx::Span span, std::string_view help = kShape) {
    ctx.error(kForm, std::move(message), span, std::string(help));
    return false;
}

// A prop read: `id` of `{ id }: P`, or `props.id`.
bool is_prop_read(const Context& ctx, const Expr& expr) {
    if (expr.kind == ExprKind::Identifier) {
        const Symbol* symbol = ctx.out.find(expr.text);
        return symbol != nullptr && symbol->kind == SymbolKind::Prop;
    }
    if (expr.kind == ExprKind::Member && expr.operands.size() == 1 && expr.operands[0] &&
        expr.operands[0]->kind == ExprKind::Identifier) {
        const Symbol* symbol = ctx.out.find(expr.operands[0]->text);
        return symbol != nullptr && symbol->kind == SymbolKind::PropsParam;
    }
    return false;
}

// `text` continues `base` at a path or query boundary. A template head (`open`) must go past the
// base, so a substitution can never extend the host name.
bool under_base(std::string_view text, std::string_view base, bool open) {
    while (base.ends_with('/')) {
        base.remove_suffix(1);
    }
    if (!text.starts_with(base)) {
        return false;
    }
    if (text.size() == base.size()) {
        return !open;
    }
    return text[base.size()] == '/' || text[base.size()] == '?';
}

bool check_url(Context& ctx, const Expr& url) {
    std::string_view head;
    bool open = false;
    if (url.kind == ExprKind::String) {
        head = url.text;
    } else if (url.kind == ExprKind::Template && !url.template_strings.empty()) {
        head = url.template_strings.front();
        open = !url.operands.empty();
        for (const jsx::ExprPtr& part : url.operands) {
            if (part && !is_prop_read(ctx, *part)) {
                return report(
                    ctx, "a `fetch` URL template substitutes props only", part->span,
                    "pass the value as a prop, or move the request into a service method");
            }
        }
    } else {
        return report(ctx, "a `fetch` URL is a string literal or a template of props", url.span);
    }
    const auto* bases = ctx.services != nullptr && ctx.services->fetch_bases
                            ? &*ctx.services->fetch_bases
                            : nullptr;
    if (bases == nullptr) {
        return true; // a tool without the project config cannot check the base
    }
    if (std::ranges::none_of(
            *bases, [&](const std::string& base) { return under_base(head, base, open); })) {
        return report(ctx,
                      "this `fetch` URL does not start with a base URL declared in tessera.json",
                      url.span,
                      "add the base to `net.baseUrls`, for example "
                      "`\"net\": { \"baseUrls\": [\"https://api.example.com\"] }`");
    }
    return true;
}

bool is_text_value(const Expr& value) {
    return value.kind == ExprKind::String || value.kind == ExprKind::Template ||
           value.kind == ExprKind::Identifier || value.kind == ExprKind::Member;
}

bool check_init(Context& ctx, const Expr& init) {
    if (init.kind != ExprKind::Object || init.spread_base || !init.computed_keys.empty()) {
        return report(ctx, "the second argument of `fetch` is an object literal", init.span);
    }
    std::string method = "GET";
    const Expr* body = nullptr;
    for (const jsx::ObjectProperty& property : init.properties) {
        if (!property.value) {
            return report(ctx, "`" + property.key + "` has no value", property.key_span);
        }
        const Expr& value = *property.value;
        if (property.key == "method") {
            static constexpr std::string_view kMethods[] = {"GET", "HEAD",  "POST",
                                                            "PUT", "PATCH", "DELETE"};
            if (value.kind != ExprKind::String ||
                std::ranges::find(kMethods, value.text) == std::end(kMethods)) {
                return report(ctx, "`method` is a literal HTTP method in capitals", value.span);
            }
            method = value.text;
        } else if (property.key == "headers") {
            if (value.kind != ExprKind::Object || value.spread_base ||
                !value.computed_keys.empty()) {
                return report(ctx, "`headers` is an object literal of strings", value.span);
            }
            for (const jsx::ObjectProperty& header : value.properties) {
                if (!header.value || !is_text_value(*header.value)) {
                    return report(ctx, "header `" + header.key + "` is a string value",
                                  header.key_span);
                }
            }
        } else if (property.key == "body") {
            if (!is_text_value(value)) {
                return report(ctx, "`body` is a string value", value.span,
                              "send a string, or make the write a service method");
            }
            body = &value;
        } else {
            return report(ctx,
                          "`fetch` option `" + property.key +
                              "` is not supported: only `method`, `headers` and `body`",
                          property.key_span,
                          "remove it; the request is cancelled with the run without a `signal`");
        }
    }
    if (body != nullptr && (method == "GET" || method == "HEAD")) {
        return report(ctx, "a `" + method + "` request has no body", body->span);
    }
    return true;
}

// `r => r.json<T>()` or `r => r.text()`.
bool check_body_read(Context& ctx, const Expr& arrow) {
    const bool shaped = arrow.kind == ExprKind::Arrow && !arrow.is_async &&
                        !arrow.arrow_block_body && arrow.params.size() == 1 &&
                        arrow.array_pattern.empty() && arrow.operands.size() == 1 &&
                        arrow.operands[0] && arrow.operands[0]->kind == ExprKind::Call &&
                        arrow.operands[0]->operands.size() == 1 && arrow.operands[0]->operands[0];
    if (!shaped) {
        return report(ctx, "the first `.then` of `fetch` reads the body: `r => r.json<T>()`",
                      arrow.span);
    }
    const Expr& read = *arrow.operands[0];
    const Expr& callee = *read.operands[0];
    if (callee.kind != ExprKind::Member || callee.operands.size() != 1 || !callee.operands[0] ||
        callee.operands[0]->kind != ExprKind::Identifier ||
        callee.operands[0]->text != arrow.params[0] ||
        (callee.text != "json" && callee.text != "text")) {
        return report(ctx, "the first `.then` of `fetch` reads the body: `r => r.json<T>()`",
                      arrow.span);
    }
    if (callee.text == "json" && read.type_args.size() != 1) {
        return report(ctx, "`json()` needs the result type: `r.json<T>()`", read.span,
                      "name the record or list it decodes, for example `r.json<Item[]>()`");
    }
    return true;
}

} // namespace

bool is_fetch_call(const Context& ctx, const Expr& expr) {
    return expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
           expr.operands[0]->kind == ExprKind::Identifier && expr.operands[0]->text == "fetch" &&
           ctx.out.find("fetch") == nullptr;
}

bool is_fetch_read(const Context& ctx, const Expr& expr) {
    return expr.kind == ExprKind::Call && expr.operands.size() == 2 && expr.operands[0] &&
           expr.operands[0]->kind == ExprKind::Member && expr.operands[0]->text == "then" &&
           expr.operands[0]->operands.size() == 1 && expr.operands[0]->operands[0] &&
           is_fetch_call(ctx, *expr.operands[0]->operands[0]) && expr.operands[1];
}

void check_awaited_fetches(Context& ctx, const Expr& arrow) {
    if (arrow.kind == ExprKind::Unary && arrow.text == "await" && arrow.operands.size() == 1 &&
        arrow.operands[0]) {
        const Expr& value = *arrow.operands[0];
        // The chain under the await, down to what it starts at.
        const Expr* current = &value;
        const Expr* first_link = nullptr;
        while (current->kind == ExprKind::Call && !current->operands.empty() &&
               current->operands[0] && current->operands[0]->kind == ExprKind::Member &&
               !current->operands[0]->operands.empty() && current->operands[0]->operands[0]) {
            first_link = current;
            current = current->operands[0]->operands[0].get();
        }
        if (is_fetch_call(ctx, *current)) {
            if (first_link != nullptr && first_link != &value) {
                (void)report(ctx,
                             "an awaited `fetch` takes only its body read: `await fetch(url)"
                             ".then(r => r.json<T>())`",
                             value.span, "move what follows into the next statements");
            } else {
                (void)check_fetch(ctx, *current, first_link);
            }
            return;
        }
    }
    auto visit = [&](const Expr& child) { check_awaited_fetches(ctx, child); };
    for_each_child(arrow, visit);
}

bool check_fetch(Context& ctx, const Expr& call, const Expr* first_link) {
    if (call.operands.size() < 2 || call.operands.size() > 3 || !call.operands[1] ||
        (call.operands.size() == 3 && !call.operands[2])) {
        return report(ctx, "`fetch` takes a URL and an optional options object", call.span);
    }
    bool ok = check_url(ctx, *call.operands[1]);
    if (call.operands.size() == 3) {
        ok = check_init(ctx, *call.operands[2]) && ok;
    }
    if (first_link == nullptr || first_link->operands[0]->text != "then" ||
        first_link->operands.size() != 2 || !first_link->operands[1]) {
        return report(ctx, "a `fetch` chain starts with `.then(r => r.json<T>())`", call.span);
    }
    return check_body_read(ctx, *first_link->operands[1]) && ok;
}

} // namespace tessera::compiler::rules::arrow_detail
