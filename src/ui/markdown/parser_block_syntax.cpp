// SPDX-License-Identifier: MIT

#include "parser_blocks_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::markdown::detail {

std::size_t leading_spaces(std::string_view text) {
    std::size_t count = 0;
    while (count < text.size() && text[count] == ' ') {
        ++count;
    }
    return count;
}

bool is_blank(std::string_view text) {
    for (char c : text) {
        if (c != ' ' && c != '\t' && c != '\r') {
            return false;
        }
    }
    return true;
}

std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

std::optional<AtxHeading> parse_atx(std::string_view line) {
    const std::size_t indent = leading_spaces(line);
    if (indent > 3 || indent >= line.size() || line[indent] != '#') {
        return std::nullopt;
    }
    std::size_t p = indent;
    while (p < line.size() && line[p] == '#') {
        ++p;
    }
    const std::size_t level = p - indent;
    if (level > 6 || (p < line.size() && line[p] != ' ' && line[p] != '\t')) {
        return std::nullopt;
    }
    std::string_view content = line.substr(p);
    while (!content.empty() && (content.front() == ' ' || content.front() == '\t')) {
        content.remove_prefix(1);
    }
    while (!content.empty() && (content.back() == ' ' || content.back() == '\t')) {
        content.remove_suffix(1);
    }
    if (!content.empty() && content.back() == '#') {
        std::size_t start = content.size();
        while (start > 0 && content[start - 1] == '#') {
            --start;
        }
        if (start == 0 || content[start - 1] == ' ' || content[start - 1] == '\t') {
            content = content.substr(0, start);
            while (!content.empty() && (content.back() == ' ' || content.back() == '\t')) {
                content.remove_suffix(1);
            }
        }
    }
    return AtxHeading{static_cast<int>(level), content};
}

bool is_thematic_break(std::string_view line) {
    const std::size_t indent = leading_spaces(line);
    if (indent > 3 || indent >= line.size()) {
        return false;
    }
    const char mark = line[indent];
    if (mark != '*' && mark != '-' && mark != '_') {
        return false;
    }
    std::size_t count = 0;
    for (std::size_t p = indent; p < line.size(); ++p) {
        const char c = line[p];
        if (c == mark) {
            ++count;
        } else if (c != ' ' && c != '\t') {
            return false;
        }
    }
    return count >= 3;
}

std::optional<int> setext_level(std::string_view line) {
    const std::size_t indent = leading_spaces(line);
    if (indent > 3 || indent >= line.size()) {
        return std::nullopt;
    }
    const char mark = line[indent];
    if (mark != '=' && mark != '-') {
        return std::nullopt;
    }
    std::size_t count = 0;
    for (std::size_t p = indent; p < line.size(); ++p) {
        const char c = line[p];
        if (c == mark) {
            ++count;
        } else if (c != ' ' && c != '\t') {
            return std::nullopt;
        }
    }
    return count >= 1 ? std::optional<int>(mark == '=' ? 1 : 2) : std::nullopt;
}

std::optional<Fence> parse_fence_open(std::string_view line) {
    const std::size_t indent = leading_spaces(line);
    if (indent > 3 || indent >= line.size()) {
        return std::nullopt;
    }
    const char mark = line[indent];
    if (mark != '`' && mark != '~') {
        return std::nullopt;
    }
    std::size_t length = 0;
    while (indent + length < line.size() && line[indent + length] == mark) {
        ++length;
    }
    if (length < 3) {
        return std::nullopt;
    }
    const std::string_view info = trim(line.substr(indent + length));
    if (mark == '`' && info.find('`') != std::string_view::npos) {
        return std::nullopt;
    }
    Fence fence;
    fence.mark = mark;
    fence.length = length;
    fence.indent = indent;
    std::size_t end = 0;
    while (end < info.size() && info[end] != ' ' && info[end] != '\t') {
        ++end;
    }
    fence.language = std::string(info.substr(0, end));
    return fence;
}

bool is_fence_close(std::string_view line, char mark, std::size_t length) {
    const std::size_t indent = leading_spaces(line);
    if (indent > 3 || indent >= line.size() || line[indent] != mark) {
        return false;
    }
    std::size_t run = 0;
    while (indent + run < line.size() && line[indent + run] == mark) {
        ++run;
    }
    if (run < length) {
        return false;
    }
    for (std::size_t p = indent + run; p < line.size(); ++p) {
        if (line[p] != ' ' && line[p] != '\t') {
            return false;
        }
    }
    return true;
}

std::optional<std::string_view> strip_blockquote(std::string_view line) {
    const std::size_t indent = leading_spaces(line);
    if (indent > 3 || indent >= line.size() || line[indent] != '>') {
        return std::nullopt;
    }
    std::size_t p = indent + 1;
    if (p < line.size() && (line[p] == ' ' || line[p] == '\t')) {
        ++p;
    }
    return line.substr(p);
}

std::optional<ListMarker> parse_list_marker(std::string_view line) {
    const std::size_t indent = leading_spaces(line);
    if (indent > 3 || indent >= line.size()) {
        return std::nullopt;
    }
    std::size_t p = indent;
    ListMarker marker;
    marker.base_indent = indent;
    const char c = line[p];
    if (c == '-' || c == '+' || c == '*') {
        marker.ordered = false;
        marker.delimiter = c;
        ++p;
    } else if (c >= '0' && c <= '9') {
        std::size_t digits = 0;
        std::uint64_t value = 0;
        while (p + digits < line.size() && line[p + digits] >= '0' && line[p + digits] <= '9' &&
               digits < 9) {
            value = value * 10 + static_cast<std::uint64_t>(line[p + digits] - '0');
            ++digits;
        }
        if (digits == 0 || p + digits >= line.size() ||
            (line[p + digits] != '.' && line[p + digits] != ')')) {
            return std::nullopt;
        }
        marker.ordered = true;
        marker.start = value;
        marker.delimiter = line[p + digits];
        p += digits + 1;
    } else {
        return std::nullopt;
    }
    if (p < line.size() && line[p] != ' ' && line[p] != '\t') {
        return std::nullopt;
    }
    std::size_t spaces = 0;
    while (p + spaces < line.size() && (line[p + spaces] == ' ' || line[p + spaces] == '\t')) {
        ++spaces;
    }
    if (spaces == 0) {
        marker.content_indent = p + 1;
        marker.content_start = p;
    } else {
        marker.content_start = p + spaces;
        marker.content_indent = p + spaces;
    }
    return marker;
}

bool same_list_kind(const ListMarker& a, const ListMarker& b) {
    return a.ordered == b.ordered && a.delimiter == b.delimiter && a.base_indent == b.base_indent;
}

std::string join_lines(const std::vector<Line>& lines, std::size_t begin, std::size_t end) {
    std::string out;
    std::size_t size = 0;
    for (std::size_t i = begin; i < end; ++i) {
        size += lines[i].text.size() + (i == begin ? 0 : 1);
    }
    out.reserve(size);
    for (std::size_t i = begin; i < end; ++i) {
        if (i != begin) {
            out += '\n';
        }
        out.append(lines[i].text);
    }
    return out;
}

} // namespace tessera::ui::markdown::detail
