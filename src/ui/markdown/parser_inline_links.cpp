// SPDX-License-Identifier: MIT

#include "parser_inline_internal.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::markdown::detail {
namespace {

struct Destination {
    std::string url;
    std::string title;
    std::size_t end = 0;
};

bool parse_destination(std::string_view text, std::size_t open_paren, Destination& out,
                       std::string& reason) {
    std::size_t p = open_paren + 1;
    while (p < text.size() && (text[p] == ' ' || text[p] == '\t' || text[p] == '\n')) {
        ++p;
    }
    if (p < text.size() && text[p] == ')') {
        out.end = p + 1;
        return true;
    }
    std::string url;
    if (p < text.size() && text[p] == '<') {
        ++p;
        bool closed = false;
        while (p < text.size()) {
            const char c = text[p];
            if (c == '\n' || c == '<') {
                reason = "a link destination in angle brackets cannot contain a newline or `<`";
                return false;
            }
            if (c == '>') {
                ++p;
                closed = true;
                break;
            }
            if (c == '\\' && p + 1 < text.size() && is_escape_punct(text[p + 1])) {
                url += text[p + 1];
                p += 2;
                continue;
            }
            url += c;
            ++p;
        }
        if (!closed) {
            reason = "the angle-bracket link destination is not closed";
            return false;
        }
    } else {
        int paren_depth = 0;
        while (p < text.size()) {
            const char c = text[p];
            if (c == '\\' && p + 1 < text.size() && is_escape_punct(text[p + 1])) {
                url += text[p + 1];
                p += 2;
                continue;
            }
            if (c == '(') {
                ++paren_depth;
                url += c;
                ++p;
                continue;
            }
            if (c == ')') {
                if (paren_depth == 0) {
                    break;
                }
                --paren_depth;
                url += c;
                ++p;
                continue;
            }
            if (is_ascii_space(c)) {
                break;
            }
            url += c;
            ++p;
        }
    }
    if (url.size() > kMaxMarkdownLinkUrlBytes) {
        reason =
            "the link destination exceeds " + std::to_string(kMaxMarkdownLinkUrlBytes) + " bytes";
        return false;
    }
    const std::size_t before_space = p;
    while (p < text.size() && (text[p] == ' ' || text[p] == '\t' || text[p] == '\n')) {
        ++p;
    }
    std::string title;
    if (p < text.size() && (text[p] == '"' || text[p] == '\'' || text[p] == '(') &&
        p != before_space) {
        const char opener = text[p];
        const char closer = opener == '(' ? ')' : opener;
        ++p;
        bool closed = false;
        while (p < text.size()) {
            const char c = text[p];
            if (c == '\\' && p + 1 < text.size() && is_escape_punct(text[p + 1])) {
                title += text[p + 1];
                p += 2;
                continue;
            }
            if (c == closer) {
                ++p;
                closed = true;
                break;
            }
            title += c;
            ++p;
        }
        if (!closed) {
            reason = "the link title is not closed";
            return false;
        }
        while (p < text.size() && (text[p] == ' ' || text[p] == '\t' || text[p] == '\n')) {
            ++p;
        }
    }
    if (p >= text.size() || text[p] != ')') {
        reason = "the link destination is not followed by `)`";
        return false;
    }
    out.url = std::move(url);
    out.title = std::move(title);
    out.end = p + 1;
    return true;
}

std::size_t find_closing_bracket(std::string_view text, std::size_t start) {
    std::size_t p = start;
    std::size_t code_run = 0;
    int brackets = 0;
    while (p < text.size()) {
        const char c = text[p];
        if (c == '\\' && p + 1 < text.size()) {
            p += 2;
            continue;
        }
        if (c == '`') {
            std::size_t run = 1;
            while (p + run < text.size() && text[p + run] == '`') {
                ++run;
            }
            if (code_run == 0) {
                code_run = run;
            } else if (code_run == run) {
                code_run = 0;
            }
            p += run;
            continue;
        }
        if (code_run == 0) {
            if (c == '[') {
                ++brackets;
            } else if (c == ']') {
                if (brackets == 0) {
                    return p;
                }
                --brackets;
            }
        }
        ++p;
    }
    return std::string_view::npos;
}

} // namespace

std::size_t find_code_span_end(std::string_view text, std::size_t start, std::size_t run) {
    std::size_t p = start;
    while (p < text.size()) {
        if (text[p] != '`') {
            ++p;
            continue;
        }
        std::size_t length = 1;
        while (p + length < text.size() && text[p + length] == '`') {
            ++length;
        }
        if (length == run) {
            return p;
        }
        p += length;
    }
    return std::string_view::npos;
}

std::string code_span_text(std::string_view raw) {
    std::string text(raw);
    for (char& c : text) {
        if (c == '\n') {
            c = ' ';
        }
    }
    if (text.size() >= 2 && text.front() == ' ' && text.back() == ' ') {
        bool all_space = true;
        for (char c : text) {
            if (c != ' ') {
                all_space = false;
                break;
            }
        }
        if (!all_space) {
            text.erase(text.begin());
            text.pop_back();
        }
    }
    return text;
}

bool parse_link_or_image(ParseState& state, std::string_view text, std::size_t start, bool image,
                         std::size_t start_line, std::size_t start_column, std::size_t& end,
                         Inline& out) {
    const std::size_t label_start = start + (image ? 2 : 1);
    const std::size_t close = find_closing_bracket(text, label_start);
    if (close == std::string_view::npos || close + 1 >= text.size() || text[close + 1] != '(') {
        return false;
    }
    Destination destination;
    std::string reason;
    if (!parse_destination(text, close + 1, destination, reason)) {
        inline_diag(state, text, start, start_line, start_column,
                    image ? DiagnosticCode::MalformedImage : DiagnosticCode::MalformedLink,
                    (image ? "malformed image: " : "malformed link: ") + reason);
        return false;
    }
    const std::string_view label = text.substr(label_start, close - label_start);
    const auto [label_line, label_col] =
        offset_position(text, label_start, start_line, start_column);
    if (state.inline_depth >= kMaxMarkdownInlineNesting) {
        state.truncated = true;
        if (!state.inline_nesting_reported) {
            state.inline_nesting_reported = true;
            inline_diag(state, text, start, start_line, start_column,
                        DiagnosticCode::InlineNestingLimit,
                        "inline emphasis/link nesting exceeds " +
                            std::to_string(kMaxMarkdownInlineNesting) + " levels");
        }
        return false;
    }
    ++state.inline_depth;
    std::vector<Inline> label_inlines = parse_inlines(state, label, label_line, label_col, false);
    --state.inline_depth;
    out = Inline{};
    out.kind = image ? InlineKind::Image : InlineKind::Link;
    out.url = std::move(destination.url);
    out.title = std::move(destination.title);
    if (image) {
        out.text = flatten_plain(label_inlines);
    } else {
        out.children = std::move(label_inlines);
    }
    end = destination.end;
    return true;
}

} // namespace tessera::ui::markdown::detail
