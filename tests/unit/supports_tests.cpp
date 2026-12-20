// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/supports.hpp"

#include <string_view>

namespace {

using tessera::ui::style::evaluate_supports;
using tessera::ui::style::parse_supports_condition;
using tessera::ui::style::PropertyRegistry;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "supports: " << message << "\n";
    }
    return condition;
}

bool matches(std::string_view text, const PropertyRegistry& registry) {
    const auto parsed = parse_supports_condition(text);
    return parsed.ok && evaluate_supports(parsed.condition, registry);
}

} // namespace

int main() {
    const PropertyRegistry registry;

    if (!expect(matches("(display: flex)", registry), "supported property/value") ||
        !expect(matches("(display: list-item)", registry), "display: list-item is supported") ||
        !expect(!matches("(display: flow-root)", registry), "unsupported display value") ||
        !expect(matches("(counter-reset: section 1)", registry) &&
                    matches("(content: counter(section))", registry),
                "counter and content grammars") ||
        !expect(!matches("(content: attr(x))", registry), "unsupported content value") ||
        !expect(matches("(margin: 10px)", registry), "shorthand supported") ||
        !expect(!matches("(unknown-property: 1)", registry), "unknown property") ||
        !expect(matches("(--token: 1)", registry), "custom property") ||
        !expect(matches("(position: fixed)", registry), "position value") ||
        !expect(!matches("(position: sticky-ish)", registry), "bad position value")) {
        return 1;
    }

    // Scroll runtime/style inputs (issue #248): the same grammar the declaration validator accepts,
    // so `@supports (overscroll-behavior: contain)` gates a fallback correctly.
    if (!expect(matches("(overscroll-behavior: contain)", registry),
                "overscroll-behavior contain") ||
        !expect(matches("(overscroll-behavior: auto)", registry) &&
                    matches("(overscroll-behavior: none)", registry),
                "overscroll-behavior auto/none") ||
        !expect(!matches("(overscroll-behavior: chain)", registry),
                "bad overscroll-behavior value") ||
        !expect(matches("(scroll-behavior: smooth)", registry) &&
                    matches("(scroll-behavior: auto)", registry),
                "scroll-behavior values") ||
        !expect(!matches("(scroll-behavior: instant)", registry), "bad scroll-behavior value") ||
        !expect(matches("(overscroll-effect: stretch)", registry) &&
                    matches("(overscroll-effect: glow)", registry) &&
                    matches("(overscroll-effect: bounce)", registry) &&
                    matches("(overscroll-effect: platform)", registry) &&
                    matches("(overscroll-effect: none)", registry),
                "overscroll-effect animation-v1 names") ||
        !expect(!matches("(overscroll-effect: auto)", registry), "bad overscroll-effect value") ||
        !expect(matches("(scrollbar-gutter: stable)", registry) &&
                    matches("(scrollbar-gutter: auto)", registry),
                "scrollbar-gutter values") ||
        !expect(!matches("(scrollbar-gutter: both-edges)", registry),
                "bad scrollbar-gutter value")) {
        return 5;
    }

    // Timing-function keywords (issue #1313): `step-start`/`step-end` are the CSS Easing 1 aliases
    // the animation parser now accepts, so `@supports` must report them supported on both the
    // animation and transition longhands.
    if (!expect(matches("(animation-timing-function: step-start)", registry) &&
                    matches("(animation-timing-function: step-end)", registry) &&
                    matches("(transition-timing-function: step-end)", registry),
                "step timing-function keywords")) {
        return 8;
    }

    if (!expect(matches("not (display: flow-root)", registry), "not") ||
        !expect(!matches("not (display: flex)", registry), "not false") ||
        !expect(matches("(display: flex) and (color: red)", registry), "and") ||
        !expect(!matches("(display: flex) and (display: flow-root)", registry), "and false") ||
        !expect(matches("(display: grid) or (display: flex)", registry), "or") ||
        !expect(!matches("(display: flow-root) or (display: flow-root)", registry), "or false")) {
        return 2;
    }

    if (!expect(matches("(display: flow-root) or (display: flex) and (display: flow-root)",
                        registry) == false,
                "and binds tighter than or") ||
        !expect(matches("((display: flow-root) or (display: flex)) and (display: flow-root)",
                        registry) == false,
                "nested condition") ||
        !expect(matches("((display: grid) or (display: flex)) and (display: block)", registry),
                "nested true condition")) {
        return 3;
    }

    if (!expect(!parse_supports_condition("").ok, "empty invalid") ||
        !expect(!parse_supports_condition("(display: flex").ok, "unterminated invalid") ||
        !expect(!parse_supports_condition("(display:)").ok, "missing value invalid") ||
        !expect(!parse_supports_condition("(display: flex) trailing").ok, "trailing invalid") ||
        !expect(!parse_supports_condition("(display: flex) and").ok, "dangling and invalid")) {
        return 4;
    }

    // A deeply nested condition must be *refused*, not parsed. Both recursions here were unbounded
    // before the depth bound: 20,000 nested `(` aborted `tessera_codegen` with 0xC00000FD, and
    // 5,000 nested `not ` reached the same depth by another route. The rejection is the point -- a
    // stack overflow in the Wasm module loses the designer's unsaved work, and this is the code
    // that receives *user-typed* CSS once the preview accepts an author stylesheet.
    {
        std::string nested_parens;
        for (int i = 0; i < 20000; ++i) {
            nested_parens += '(';
        }
        nested_parens += "display: grid";
        for (int i = 0; i < 20000; ++i) {
            nested_parens += ')';
        }
        if (!expect(!parse_supports_condition(nested_parens).ok, "deeply nested parens refused")) {
            return 5;
        }

        std::string nested_not;
        for (int i = 0; i < 5000; ++i) {
            nested_not += "not ";
        }
        nested_not += "(display: grid)";
        if (!expect(!parse_supports_condition(nested_not).ok, "deeply nested not refused")) {
            return 6;
        }

        // A shallow condition is still accepted, so the bound did not accidentally become a floor:
        // a parser that refused everything would pass the two checks above.
        std::string shallow;
        for (int i = 0; i < 8; ++i) {
            shallow += '(';
        }
        shallow += "display: grid";
        for (int i = 0; i < 8; ++i) {
            shallow += ')';
        }
        if (!expect(parse_supports_condition(shallow).ok, "eight levels still parse")) {
            return 7;
        }
    }

    tessera::testing::out() << "supports: ok\n";
    return 0;
}
