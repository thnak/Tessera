// SPDX-License-Identifier: MIT

#include "genui_css.hpp"
#include "genui_trust.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"
#include "tessera/ui/style/syntax/tokenizer.hpp"

#include <cctype>
#include <memory>
#include <string>
#include <utility>

namespace tessera::genui_spike {
namespace {

namespace style = tessera::ui::style;

Diagnostic diag(std::string code, std::string stage, std::string detail) {
    return Diagnostic{std::move(code), std::move(stage), std::move(detail)};
}

// `url()` targets that leave the origin: an absolute URL with a scheme (`https:`, `data:`,
// `javascript:`), or a protocol-relative `//` one. A relative path or a fragment stays inside the
// host's own content and is allowed.
bool is_external_url(std::string_view url) {
    if (url.starts_with("//")) {
        return true;
    }
    const std::size_t colon = url.find(':');
    if (colon == std::string_view::npos || colon == 0) {
        return false;
    }
    if (!std::isalpha(static_cast<unsigned char>(url.front()))) {
        return false;
    }
    for (std::size_t index = 1; index < colon; ++index) {
        const char c = url[index];
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '+' || c == '-' || c == '.')) {
            return false;
        }
    }
    return true;
}

// The argument of the `url(` whose Function token was just read, or an empty view at end of input.
// Strings contribute their unquoted value, so `url("x")`, `url(x)` and `url( x )` agree.
std::string url_argument(style::Tokenizer& tokenizer) {
    std::string out;
    for (;;) {
        const style::Token token = tokenizer.next();
        if (token.type == style::TokenType::Eof || token.type == style::TokenType::RightParen ||
            token.type == style::TokenType::Semicolon) {
            break;
        }
        if (token.type == style::TokenType::Whitespace || token.type == style::TokenType::Comment) {
            continue;
        }
        if (token.type == style::TokenType::String) {
            out.append(token.value);
        } else {
            out.append(token.text);
        }
    }
    return out;
}

} // namespace

std::expected<std::shared_ptr<const style::PreparedStyleSheet>, Diagnostic>
prepare_unit_stylesheet(std::string_view source, const SandboxLimits& limits,
                        TrustProfile profile) {
    const TrustPolicy policy = policy_for(profile);
    if (source.size() > limits.max_stylesheet_bytes) {
        return std::unexpected(diag("GENUI_LIMIT_STYLESHEET_BYTES", "css",
                                    std::to_string(source.size()) + " bytes exceed the " +
                                        std::to_string(limits.max_stylesheet_bytes) +
                                        " byte stylesheet limit"));
    }
    // One token pass for the two constructs the profile refuses. The parser has no way to hand
    // back a refused `@import`, and scanning tokens (not text) keeps a comment or a string that
    // mentions `@import` from being mistaken for the at-rule.
    style::Tokenizer tokenizer(source);
    for (;;) {
        const style::Token token = tokenizer.next();
        if (token.type == style::TokenType::Eof) {
            break;
        }
        if (token.type == style::TokenType::AtKeyword && token.value == "import") {
            if (!policy.css_imports) {
                return std::unexpected(diag("GENUI_CSS_IMPORT_DENIED", "css",
                                            "@import is not allowed in a unit stylesheet (offset " +
                                                std::to_string(token.offset) +
                                                "; a unit's CSS is scoped to its subtree "
                                                "and the host resolves no stylesheet imports)"));
            }
        }
        if (token.type == style::TokenType::Function && token.value == "url") {
            const std::string url = url_argument(tokenizer);
            if (is_external_url(url) && !policy.css_external_urls) {
                return std::unexpected(
                    diag("GENUI_CSS_URL_DENIED", "css",
                         "an external URL is not allowed in a unit stylesheet: " + url +
                             (policy.network == NetworkAccess::Denied
                                  ? " (untrusted profile: no network URLs)"
                                  : " (the app's network policy resolves no external URL)")));
            }
        }
    }

    style::PreparedStyleSheet prepared =
        style::prepare_stylesheet(source, style::PropertyRegistry{},
                                  style::PrepareOptions{style::ImportResolver{}, "unit.css"});
    for (const style::StyleDiagnostic& diagnostic : prepared.diagnostics) {
        if (diagnostic.kind != style::StyleDiagnosticKind::ImportError) {
            continue;
        }
        return std::unexpected(
            diag("GENUI_CSS_IMPORT_DENIED", "css",
                 (diagnostic.property.empty() ? std::string("an @import was not resolved")
                                              : diagnostic.property) +
                     ": " + diagnostic.message));
    }
    return std::make_shared<const style::PreparedStyleSheet>(std::move(prepared));
}

} // namespace tessera::genui_spike
