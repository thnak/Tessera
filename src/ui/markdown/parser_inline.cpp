// SPDX-License-Identifier: MIT

#include "parser_inline_internal.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::markdown::detail {

bool is_ascii_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

bool is_ascii_punct(char c) {
    if (c == '\0') {
        return false;
    }
    const unsigned char u = static_cast<unsigned char>(c);
    return u < 128U && std::ispunct(u) != 0;
}

bool is_escape_punct(char c) {
    return c != '\0' && is_ascii_punct(c);
}

std::pair<std::size_t, std::size_t> offset_position(std::string_view text, std::size_t offset,
                                                    std::size_t start_line,
                                                    std::size_t start_column) {
    std::size_t line = start_line;
    std::size_t line_start = 0;
    for (std::size_t i = 0; i < offset && i < text.size(); ++i) {
        if (text[i] == '\n') {
            ++line;
            line_start = i + 1;
        }
    }
    const std::size_t column =
        line == start_line ? start_column + (offset - line_start) : (offset - line_start) + 1;
    return {line, column};
}

void inline_diag(ParseState& state, std::string_view text, std::size_t offset,
                 std::size_t start_line, std::size_t start_column, DiagnosticCode code,
                 std::string message) {
    const auto [line, column] = offset_position(text, offset, start_line, start_column);
    state.diag(code, line, column, std::move(message));
}

std::string flatten_plain(const std::vector<Inline>& nodes) {
    std::string out;
    for (const Inline& node : nodes) {
        switch (node.kind) {
        case InlineKind::Text:
        case InlineKind::Code:
            out += node.text;
            break;
        case InlineKind::SoftBreak:
            out += ' ';
            break;
        case InlineKind::HardBreak:
            out += '\n';
            break;
        case InlineKind::Emphasis:
        case InlineKind::Strong:
        case InlineKind::Link:
            out += flatten_plain(node.children);
            break;
        case InlineKind::Image:
            out += node.text;
            break;
        }
    }
    return out;
}

namespace {

struct Piece {
    enum class Kind : std::uint8_t { Node, Delim };
    Kind kind = Kind::Node;
    Inline node;
    char delim = '*';
    int count = 0;
    bool can_open = false;
    bool can_close = false;
};

Inline make_text(std::string text) {
    Inline out;
    out.kind = InlineKind::Text;
    out.text = std::move(text);
    return out;
}

Inline make_break(InlineKind kind) {
    Inline out;
    out.kind = kind;
    return out;
}

bool push_inline_piece(ParseState& state, std::vector<Piece>& pieces, Inline node) {
    if (!state.take_inline()) {
        return false;
    }
    Piece piece;
    piece.node = std::move(node);
    pieces.push_back(std::move(piece));
    return true;
}

bool push_delim_piece(ParseState& state, std::vector<Piece>& pieces, char ch, int count,
                      bool can_open, bool can_close) {
    if (!state.take_inline()) {
        return false;
    }
    Piece piece;
    piece.kind = Piece::Kind::Delim;
    piece.delim = ch;
    piece.count = count;
    piece.can_open = can_open;
    piece.can_close = can_close;
    pieces.push_back(std::move(piece));
    return true;
}

std::vector<Inline> pieces_to_inlines(std::vector<Piece> pieces) {
    std::vector<Inline> out;
    const auto append = [&](Inline node) {
        if (node.kind == InlineKind::Text && !out.empty() && out.back().kind == InlineKind::Text) {
            out.back().text += node.text;
            return;
        }
        out.push_back(std::move(node));
    };
    for (Piece& piece : pieces) {
        if (piece.kind == Piece::Kind::Node) {
            append(std::move(piece.node));
        } else {
            append(make_text(std::string(static_cast<std::size_t>(piece.count), piece.delim)));
        }
    }
    return out;
}

int inline_depth(const Inline& node) {
    int deepest = 0;
    for (const Inline& child : node.children) {
        deepest = std::max(deepest, inline_depth(child));
    }
    return 1 + deepest;
}

void process_emphasis(ParseState& state, std::vector<Piece>& pieces) {
    for (;;) {
        bool paired = false;
        for (std::size_t ci = 0; ci < pieces.size(); ++ci) {
            Piece& closer = pieces[ci];
            if (closer.kind != Piece::Kind::Delim || !closer.can_close || closer.count <= 0) {
                continue;
            }
            bool found_opener = false;
            for (std::size_t oi = ci; oi > 0; --oi) {
                Piece& opener = pieces[oi - 1];
                if (opener.kind != Piece::Kind::Delim || opener.delim != closer.delim ||
                    !opener.can_open || opener.count <= 0) {
                    continue;
                }
                if ((opener.can_close || closer.can_open) &&
                    (opener.count + closer.count) % 3 == 0 &&
                    (opener.count % 3 != 0 || closer.count % 3 != 0)) {
                    continue;
                }
                const int use = (opener.count >= 2 && closer.count >= 2) ? 2 : 1;
                std::vector<Piece> inner;
                inner.reserve(ci - oi);
                for (std::size_t k = oi; k < ci; ++k) {
                    inner.push_back(std::move(pieces[k]));
                }
                Inline wrapper;
                wrapper.kind = use == 2 ? InlineKind::Strong : InlineKind::Emphasis;
                wrapper.children = pieces_to_inlines(std::move(inner));
                int depth = 1;
                for (const Inline& child : wrapper.children) {
                    depth = std::max(depth, 1 + inline_depth(child));
                }
                if (depth > static_cast<int>(kMaxMarkdownInlineNesting)) {
                    state.truncated = true;
                    if (!state.inline_nesting_reported) {
                        state.inline_nesting_reported = true;
                        state.diag(DiagnosticCode::InlineNestingLimit, 1, 1,
                                   "inline emphasis/link nesting exceeds " +
                                       std::to_string(kMaxMarkdownInlineNesting) + " levels");
                    }
                    continue;
                }
                found_opener = true;
                std::vector<Piece> next;
                next.reserve(pieces.size() - (ci - oi));
                for (std::size_t k = 0; k < oi - 1; ++k) {
                    next.push_back(std::move(pieces[k]));
                }
                if (opener.count > use) {
                    Piece leftover;
                    leftover.kind = Piece::Kind::Delim;
                    leftover.delim = opener.delim;
                    leftover.count = opener.count - use;
                    leftover.can_open = opener.can_open;
                    leftover.can_close = opener.can_close;
                    next.push_back(std::move(leftover));
                }
                Piece node;
                node.node = std::move(wrapper);
                next.push_back(std::move(node));
                if (closer.count > use) {
                    Piece leftover;
                    leftover.kind = Piece::Kind::Delim;
                    leftover.delim = closer.delim;
                    leftover.count = closer.count - use;
                    leftover.can_open = closer.can_open;
                    leftover.can_close = closer.can_close;
                    next.push_back(std::move(leftover));
                }
                for (std::size_t k = ci + 1; k < pieces.size(); ++k) {
                    next.push_back(std::move(pieces[k]));
                }
                pieces = std::move(next);
                paired = true;
                break;
            }
            if (paired) {
                break;
            }
            (void)found_opener;
            closer.can_close = false;
        }
        if (!paired) {
            break;
        }
    }
}

} // namespace

std::vector<Inline> parse_inlines(ParseState& state, std::string_view text, std::size_t start_line,
                                  std::size_t start_column, bool allow_links) {
    std::vector<Piece> pieces;
    std::string pending;
    const auto flush_text = [&]() -> bool {
        if (pending.empty()) {
            return true;
        }
        if (!push_inline_piece(state, pieces, make_text(std::move(pending)))) {
            pending.clear();
            return false;
        }
        pending.clear();
        return true;
    };
    std::size_t p = 0;
    bool stopped = false;
    while (p < text.size()) {
        const char c = text[p];
        if (stopped) {
            break;
        }
        if (c == '\n') {
            std::size_t trim = pending.size();
            while (trim > 0 && pending[trim - 1] == ' ') {
                --trim;
            }
            const bool hard = pending.size() - trim >= 2;
            pending.resize(trim);
            if (!flush_text()) {
                stopped = true;
                break;
            }
            if (!push_inline_piece(
                    state, pieces,
                    make_break(hard ? InlineKind::HardBreak : InlineKind::SoftBreak))) {
                stopped = true;
                break;
            }
            ++p;
            continue;
        }
        if (c == '\\') {
            if (p + 1 < text.size()) {
                const char next = text[p + 1];
                if (next == '\n') {
                    size_t trim = pending.size();
                    while (trim > 0 && pending[trim - 1] == ' ') {
                        --trim;
                    }
                    pending.resize(trim);
                    if (!flush_text()) {
                        stopped = true;
                        break;
                    }
                    if (!push_inline_piece(state, pieces, make_break(InlineKind::HardBreak))) {
                        stopped = true;
                        break;
                    }
                    p += 2;
                    continue;
                }
                if (is_escape_punct(next)) {
                    pending += next;
                    p += 2;
                    continue;
                }
            }
            pending += '\\';
            ++p;
            continue;
        }
        if (c == '`') {
            std::size_t run = 1;
            while (p + run < text.size() && text[p + run] == '`') {
                ++run;
            }
            const std::size_t closing = find_code_span_end(text, p + run, run);
            if (closing == std::string_view::npos) {
                pending.append(text.substr(p, run));
                p += run;
                continue;
            }
            if (!flush_text()) {
                stopped = true;
                break;
            }
            Inline code;
            code.kind = InlineKind::Code;
            code.text = code_span_text(text.substr(p + run, closing - (p + run)));
            if (!push_inline_piece(state, pieces, std::move(code))) {
                stopped = true;
                break;
            }
            p = closing + run;
            continue;
        }
        if (c == '!' && p + 1 < text.size() && text[p + 1] == '[') {
            Inline image;
            std::size_t end = p;
            if (parse_link_or_image(state, text, p, true, start_line, start_column, end, image)) {
                if (!flush_text()) {
                    stopped = true;
                    break;
                }
                if (!push_inline_piece(state, pieces, std::move(image))) {
                    stopped = true;
                    break;
                }
                p = end;
                continue;
            }
            pending += "![";
            p += 2;
            continue;
        }
        if (c == '[' && allow_links) {
            Inline link;
            std::size_t end = p;
            if (parse_link_or_image(state, text, p, false, start_line, start_column, end, link)) {
                if (!flush_text()) {
                    stopped = true;
                    break;
                }
                if (!push_inline_piece(state, pieces, std::move(link))) {
                    stopped = true;
                    break;
                }
                p = end;
                continue;
            }
            pending += '[';
            ++p;
            continue;
        }
        if (c == '*' || c == '_') {
            std::size_t run = 1;
            while (p + run < text.size() && text[p + run] == c) {
                ++run;
            }
            const char prev = p == 0 ? '\0' : text[p - 1];
            const char next = p + run < text.size() ? text[p + run] : '\0';
            const bool prev_space = is_ascii_space(prev);
            const bool next_space = is_ascii_space(next);
            const bool prev_punct = is_ascii_punct(prev);
            const bool next_punct = is_ascii_punct(next);
            const bool left = !next_space && (!next_punct || prev_space || prev_punct);
            const bool right = !prev_space && (!prev_punct || next_space || next_punct);
            const bool can_open = c == '_' ? left && (!right || prev_punct) : left;
            const bool can_close = c == '_' ? right && (!left || next_punct) : right;
            if (!can_open && !can_close) {
                pending.append(text.substr(p, run));
                p += run;
                continue;
            }
            if (!flush_text()) {
                stopped = true;
                break;
            }
            if (!push_delim_piece(state, pieces, c, static_cast<int>(run), can_open, can_close)) {
                stopped = true;
                break;
            }
            p += run;
            continue;
        }
        pending += c;
        ++p;
    }
    if (!stopped) {
        (void)flush_text();
    }
    process_emphasis(state, pieces);
    return pieces_to_inlines(std::move(pieces));
}

} // namespace tessera::ui::markdown::detail
