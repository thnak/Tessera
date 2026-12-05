// SPDX-License-Identifier: MIT

#include "property_font_variant.hpp"
#include "property_list_style.hpp"
#include "property_text_decoration.hpp"
#include "scroll_snap_values.hpp"
#include "substitution.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/backdrop_filter.hpp"
#include "tessera/ui/style/color.hpp"
#include "tessera/ui/style/cursor_value.hpp"
#include "tessera/ui/style/filter_value.hpp"
#include "tessera/ui/style/grid_values.hpp"
#include "tessera/ui/style/interaction_values.hpp"
#include "tessera/ui/style/list_style.hpp"
#include "tessera/ui/style/selector.hpp"
#include "tessera/ui/style/supports.hpp"
#include "tessera/ui/style/text_decoration.hpp"
#include "tessera/ui/style/transform.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {

using tessera::detail::lower;
namespace {

std::string trim(std::string_view value) {
    return std::string(tessera::detail::trim(value));
}

bool is_word_char(unsigned char c) {
    return std::isalnum(c) != 0 || c == '-' || c == '_';
}

bool keyword_in(std::string_view value, const std::vector<std::string_view>& allowed) {
    const std::string normalized = lower(trim(value));
    return std::find(allowed.begin(), allowed.end(), normalized) != allowed.end();
}

bool value_supported(std::string_view property, std::string_view value) {
    const std::string normalized = lower(trim(value));
    if (normalized.empty()) {
        return false;
    }
    if (normalized == "inherit" || normalized == "initial" || normalized == "unset" ||
        normalized == "revert" || normalized == "revert-layer" ||
        detail::has_substitution_function(normalized)) {
        return true;
    }

    if (property == "display") {
        return keyword_in(normalized, {"block", "inline", "inline-block", "flex", "inline-flex",
                                       "grid", "inline-grid", "none", "contents", "table",
                                       "inline-table", "table-row", "table-cell", "table-row-group",
                                       "table-header-group", "table-footer-group", "table-column",
                                       "table-column-group", "table-caption"});
    }
    if (property == "position") {
        return keyword_in(normalized, {"static", "relative", "absolute", "fixed", "sticky"});
    }
    if (property == "flex-direction") {
        return keyword_in(normalized, {"row", "row-reverse", "column", "column-reverse"});
    }
    if (property == "flex-wrap") {
        return keyword_in(normalized, {"nowrap", "wrap", "wrap-reverse"});
    }
    if (property == "overflow" || property == "overflow-x" || property == "overflow-y") {
        return keyword_in(normalized, {"visible", "hidden", "scroll", "auto", "clip"});
    }
    // Scroll runtime/style inputs (stylesheet-v1 section 11). `@supports` is exactly as strict as
    // the declaration validator, so a stylesheet can gate its fallback on what the engine accepts.
    if (property == "scroll-behavior") {
        return keyword_in(normalized, {"auto", "smooth"});
    }
    if (property == "overscroll-behavior") {
        return keyword_in(normalized, {"auto", "contain", "none"});
    }
    if (property == "overscroll-effect") {
        return keyword_in(normalized, {"none", "glow", "stretch", "bounce", "platform"});
    }
    if (property == "scrollbar-gutter") {
        return keyword_in(normalized, {"auto", "stable"});
    }
    // Individual transforms and the scroll-snap family (issue #1308): the declaration grammar
    // again.
    if (property == "translate" || property == "rotate" || property == "scale") {
        return valid_individual_transform(property, normalized);
    }
    if (is_scroll_snap_property(property)) {
        return scroll_snap_value_valid(property, normalized);
    }
    if (property == "box-sizing") {
        return keyword_in(normalized, {"content-box", "border-box"});
    }
    // Glass (glass-v1 section 2): `@supports (backdrop-filter: blur(1px))` is true wherever glass
    // is implemented, and `@supports` is exactly as strict as the declaration validator, so a
    // stylesheet can gate its fallback on the same grammar the engine accepts.
    if (property == "backdrop-filter" || property == "-webkit-backdrop-filter") {
        return parse_backdrop_filter(normalized).ok();
    }
    if (property == "filter") {
        return parse_filter(normalized).ok();
    }
    if (property == "font-style") {
        return keyword_in(normalized, {"normal", "italic", "oblique"});
    }
    if (property == "white-space") {
        return keyword_in(normalized,
                          {"normal", "nowrap", "pre", "pre-wrap", "pre-line", "break-spaces"});
    }
    if (property == "text-align") {
        return keyword_in(normalized, {"start", "end", "left", "right", "center", "justify"});
    }
    if (property == "text-transform") {
        return keyword_in(normalized, {"none", "capitalize", "uppercase", "lowercase"});
    }
    if (property == "text-decoration") {
        return !expand_text_decoration_shorthand(
                    Declaration{"text-decoration", normalized, false, 0})
                    .declarations.empty();
    }
    if (property == "font-variant") {
        return !expand_font_variant_shorthand(Declaration{"font-variant", normalized, false, 0})
                    .declarations.empty();
    }
    if (property == "list-style") {
        return !expand_list_style_shorthand(Declaration{"list-style", normalized, false, 0})
                    .declarations.empty();
    }
    if (property == "list-style-type") {
        return parse_list_style_type(normalized).has_value();
    }
    if (property == "list-style-position") {
        return is_supported_list_style_position(normalized);
    }
    if (property == "text-decoration-line") {
        return parse_text_decoration_line(normalized).has_value();
    }
    if (property == "text-decoration-style") {
        return is_supported_text_decoration_style(normalized);
    }
    if (property == "text-decoration-color") {
        return normalized == "currentcolor" || parse_color(normalized).ok;
    }
    if (property == "text-decoration-thickness") {
        return is_supported_text_decoration_thickness(normalized);
    }
    if (property == "vertical-align") {
        return is_supported_vertical_align(normalized);
    }
    if (property == "text-overflow") {
        // One value only: the two-value `<overflow> <side>` form is not implemented (the registry
        // rejects it too, docs/design/text.md section 6.3).
        return keyword_in(normalized, {"clip", "ellipsis"});
    }
    if (property == "visibility") {
        return keyword_in(normalized, {"visible", "hidden", "collapse"});
    }
    if (property == "direction") {
        return keyword_in(normalized, {"ltr", "rtl"});
    }
    // CSS Grid (issue #249, docs/specs/grid-v1.md): `@supports` is exactly as strict as the
    // declaration validator, so a stylesheet can gate its grid fallback on the same grammar the
    // engine accepts.
    if (property == "grid-template-columns" || property == "grid-template-rows") {
        return parse_grid_template(normalized).valid;
    }
    if (property == "grid-column" || property == "grid-row") {
        return parse_grid_line(normalized).valid;
    }
    if (property == "grid-auto-flow") {
        return is_supported_grid_auto_flow(normalized);
    }
    if (property == "justify-items" || property == "justify-self") {
        return is_supported_grid_alignment(normalized);
    }
    if (property == "writing-mode") {
        return keyword_in(normalized, {"horizontal-tb", "vertical-rl", "vertical-lr"});
    }
    // Interaction properties (issue #247, stylesheet-v1 section 11): `@supports` is exactly as
    // strict as the declaration validator, so a stylesheet can gate its fallback on the same
    // grammar.
    if (is_interaction_value_property(property)) {
        return is_supported_interaction_value(property, normalized);
    }
    // `cursor` (issue #191): the same keyword table the validator and the scene sync use, so
    // `@supports (cursor: pointer)` is true and `@supports (cursor: url(x))` is false.
    if (property == "cursor") {
        return is_supported_cursor_value(normalized);
    }
    return true;
}

// `selector(<selector list>)`: the argument of a `@supports` selector query, or an empty view when
// `content` is not exactly that form.
std::string_view selector_argument(std::string_view content) {
    constexpr std::string_view kKeyword = "selector(";
    std::size_t end = content.size();
    while (end > 0 && std::isspace(static_cast<unsigned char>(content[end - 1])) != 0) {
        --end;
    }
    const std::string_view text = content.substr(0, end);
    if (text.size() <= kKeyword.size() || text.back() != ')') {
        return {};
    }
    for (std::size_t i = 0; i < kKeyword.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(text[i])) != kKeyword[i]) {
            return {};
        }
    }
    return text.substr(kKeyword.size(), text.size() - kKeyword.size() - 1);
}

// The nesting budget for a `@supports` condition, matching the at-rule, selector and var() bounds
// in spirit: a stylesheet must not be able to abort the compiler by nesting conditions. Both ways
// this grammar nests are counted by the same counter, because both build the same tree -- a
// parenthesised group (`( ( ... ) )`, which recurses through a nested parser) and a run of `not`
// (which recurses through `parse_unary`). Exceeding it is a diagnostic, not a crash.
//
// The number matters for one reason beyond taste: this parser runs on the compiled stylesheet of
// the NATIVE app, so a stylesheet from an untrusted source reaches it on the build side, not only
// in the design-time preview. #410 bounded the at-rule and selector recursion; this grammar is the
// one it left open, and a 40 KB file of nested `(` crashed `tessera_codegen` with a stack overflow
// (0xC00000FD) until this bound existed.
inline constexpr int kMaxSupportsDepth = 32;

class SupportsParser {
public:
    explicit SupportsParser(std::string_view text, int depth = 0)
        : text_(text),
          depth_(depth) {}

    SupportsParseResult parse() {
        SupportsParseResult result;
        // A nested parser is a nested parenthesised group, so its own depth is the entry point of
        // that recursion. Refusing here is what makes `((((...))))` a failed condition instead of a
        // stack overflow: the group is dropped with a diagnostic like any other bad condition.
        if (depth_ >= kMaxSupportsDepth) {
            result.ok = false;
            result.error_offset = position_;
            return result;
        }
        result.condition = parse_or();
        skip_space();
        if (!ok_ || position_ != text_.size()) {
            result.ok = false;
            result.error_offset = position_;
        }
        return result;
    }

private:
    void skip_space() {
        while (position_ < text_.size() &&
               std::isspace(static_cast<unsigned char>(text_[position_])) != 0) {
            ++position_;
        }
    }

    bool consume_word(std::string_view word) {
        skip_space();
        if (position_ + word.size() > text_.size()) {
            return false;
        }
        for (std::size_t i = 0; i < word.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(text_[position_ + i])) != word[i]) {
                return false;
            }
        }
        const std::size_t end = position_ + word.size();
        if (end < text_.size() && is_word_char(static_cast<unsigned char>(text_[end])) != 0) {
            return false;
        }
        position_ = end;
        return true;
    }

    // The index of the `(` of a `selector(` function at the current position, or npos.
    std::size_t selector_function_open() const {
        constexpr std::string_view kKeyword = "selector";
        if (position_ + kKeyword.size() >= text_.size()) {
            return std::string_view::npos;
        }
        for (std::size_t i = 0; i < kKeyword.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(text_[position_ + i])) != kKeyword[i]) {
                return std::string_view::npos;
            }
        }
        const std::size_t open = position_ + kKeyword.size();
        return text_[open] == '(' ? open : std::string_view::npos;
    }

    std::size_t matching_paren(std::size_t open) const {
        int depth = 0;
        char quote = 0;
        for (std::size_t i = open; i < text_.size(); ++i) {
            const char c = text_[i];
            if (quote != 0) {
                if (c == '\\' && i + 1 < text_.size()) {
                    ++i;
                } else if (c == quote) {
                    quote = 0;
                }
            } else if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '(') {
                ++depth;
            } else if (c == ')') {
                --depth;
                if (depth == 0) {
                    return i;
                }
            }
        }
        return std::string_view::npos;
    }

    std::size_t top_level_colon(std::string_view text) const {
        int depth = 0;
        char quote = 0;
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (quote != 0) {
                if (c == '\\' && i + 1 < text.size()) {
                    ++i;
                } else if (c == quote) {
                    quote = 0;
                }
            } else if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '(') {
                ++depth;
            } else if (c == ')') {
                --depth;
            } else if (c == ':' && depth == 0) {
                return i;
            }
        }
        return std::string_view::npos;
    }

    SupportsCondition parse_or() {
        std::vector<SupportsCondition> children;
        children.push_back(parse_and());
        while (consume_word("or")) {
            children.push_back(parse_and());
        }
        if (children.size() == 1) {
            return std::move(children.front());
        }
        SupportsCondition condition;
        condition.kind = SupportsKind::Or;
        condition.children = std::move(children);
        return condition;
    }

    SupportsCondition parse_and() {
        std::vector<SupportsCondition> children;
        children.push_back(parse_unary());
        while (consume_word("and")) {
            children.push_back(parse_unary());
        }
        if (children.size() == 1) {
            return std::move(children.front());
        }
        SupportsCondition condition;
        condition.kind = SupportsKind::And;
        condition.children = std::move(children);
        return condition;
    }

    SupportsCondition parse_unary() {
        skip_space();
        if (consume_word("not")) {
            // `not` recurses through parse_unary, so a run of them is a nesting level like a
            // parenthesised group: count it and refuse rather than recurse off the stack.
            if (depth_ + 1 >= kMaxSupportsDepth) {
                ok_ = false;
                return {};
            }
            ++depth_;
            SupportsCondition condition;
            condition.kind = SupportsKind::Not;
            condition.children.push_back(parse_unary());
            --depth_;
            return condition;
        }
        return parse_primary();
    }

    SupportsCondition parse_primary() {
        skip_space();
        // `selector(<selector list>)` is a bare function form: CSS writes `@supports selector(...)`
        // without a wrapping parenthesis (stylesheet-v1 section 6.4).
        const std::size_t selector_open = selector_function_open();
        if (selector_open != std::string_view::npos) {
            const std::size_t close = matching_paren(selector_open);
            if (close == std::string_view::npos) {
                ok_ = false;
                return {};
            }
            SupportsCondition condition;
            condition.kind = SupportsKind::Selector;
            condition.selector = trim(text_.substr(selector_open + 1, close - selector_open - 1));
            position_ = close + 1;
            if (condition.selector.empty()) {
                ok_ = false;
            }
            return condition;
        }
        if (position_ >= text_.size() || text_[position_] != '(') {
            ok_ = false;
            return {};
        }
        const std::size_t close = matching_paren(position_);
        if (close == std::string_view::npos) {
            ok_ = false;
            return {};
        }

        const std::string_view content = text_.substr(position_ + 1, close - position_ - 1);
        position_ = close + 1;
        // `selector(<selector list>)` has no top-level colon and is not a nested condition: it asks
        // the selector engine whether it implements the selector (stylesheet-v1 section 6.4). This
        // is how a stylesheet gates its `::part()` rules on support.
        if (const std::string_view inner = selector_argument(content); !inner.empty()) {
            SupportsCondition condition;
            condition.kind = SupportsKind::Selector;
            condition.selector = trim(inner);
            if (condition.selector.empty()) {
                ok_ = false;
            }
            return condition;
        }
        const std::size_t colon = top_level_colon(content);
        if (colon != std::string_view::npos) {
            SupportsCondition condition;
            condition.kind = SupportsKind::Declaration;
            condition.property = trim(content.substr(0, colon));
            condition.value = trim(content.substr(colon + 1));
            if (condition.property.empty() || condition.value.empty()) {
                ok_ = false;
            }
            return condition;
        }

        SupportsParser nested(content, depth_ + 1);
        SupportsParseResult parsed = nested.parse();
        if (!parsed.ok) {
            ok_ = false;
            return {};
        }
        return std::move(parsed.condition);
    }

    std::string_view text_;
    std::size_t position_ = 0;
    bool ok_ = true;
    // How many `@supports` groups enclose this parser (see kMaxSupportsDepth).
    int depth_ = 0;
};

} // namespace

SupportsParseResult parse_supports_condition(std::string_view text) {
    SupportsParser parser(text);
    return parser.parse();
}

bool evaluate_supports(const SupportsCondition& condition, const PropertyRegistry& registry) {
    switch (condition.kind) {
    case SupportsKind::Declaration: {
        const std::string property = lower(trim(condition.property));
        return registry.supported(property) && value_supported(property, condition.value);
    }
    case SupportsKind::Selector:
        return selector_supported(condition.selector);
    case SupportsKind::Not:
        return condition.children.empty()
                   ? false
                   : !evaluate_supports(condition.children.front(), registry);
    case SupportsKind::And:
        for (const SupportsCondition& child : condition.children) {
            if (!evaluate_supports(child, registry)) {
                return false;
            }
        }
        return !condition.children.empty();
    case SupportsKind::Or:
        for (const SupportsCondition& child : condition.children) {
            if (evaluate_supports(child, registry)) {
                return true;
            }
        }
        return false;
    }
    return false;
}

} // namespace tessera::ui::style
