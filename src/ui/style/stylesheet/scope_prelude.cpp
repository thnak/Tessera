// SPDX-License-Identifier: MIT

#include "scope_prelude.hpp"
#include "tessera/detail/text_util.hpp"

#include <string>

namespace tessera::ui::style {

using tessera::detail::lower;

namespace {

std::string trim(std::string_view value) {
    return std::string(tessera::detail::trim(value));
}

} // namespace

// `@scope (<start>) [to (<end>)]` (issue #622): the prelude is a parenthesised selector list, an
// optional `to` and a second parenthesised selector list. Returns false when the prelude is not
// that form, so the block is dropped with a diagnostic instead of applying unscoped.
bool parse_scope_prelude(std::string_view prelude, ScopeRegion& region) {
    // `trim` returns an owning string, so the view must borrow from a named local: binding it to a
    // temporary would leave `text` dangling before the first group is read. The same applies to the
    // two re-trims below, which is why they assign to `owned` first.
    std::string owned = trim(prelude);
    if (owned.empty()) {
        return true; // prelude-less `@scope { }`: the whole sheet is the scope
    }
    std::string_view text = owned;
    const auto take_group = [&text, &owned](SelectorList& out) {
        if (text.empty() || text.front() != '(') {
            return false;
        }
        // The matching `)` of the opening one, so a selector list with its own parentheses (a
        // `:not(...)`, an `:nth-child(...)`) stays inside the group.
        int depth = 0;
        std::size_t close = std::string_view::npos;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '(') {
                ++depth;
            } else if (text[i] == ')') {
                --depth;
                if (depth == 0) {
                    close = i;
                    break;
                }
            }
        }
        if (close == std::string_view::npos) {
            return false;
        }
        const SelectorParseResult parsed = parse_selector_list(text.substr(1, close - 1));
        if (!parsed.ok || parsed.list.selectors.empty()) {
            return false;
        }
        out = parsed.list;
        owned = trim(text.substr(close + 1));
        text = owned;
        return true;
    };

    if (!take_group(region.start)) {
        return false;
    }
    region.has_end = false;
    if (text.empty()) {
        return true;
    }
    // `to (<end>)`: the keyword is case-insensitive, as every CSS keyword is.
    if (text.size() < 2 || lower(text.substr(0, 2)) != "to") {
        return false;
    }
    owned = trim(text.substr(2));
    text = owned;
    if (!take_group(region.end)) {
        return false;
    }
    region.has_end = true;
    return text.empty();
}

} // namespace tessera::ui::style
