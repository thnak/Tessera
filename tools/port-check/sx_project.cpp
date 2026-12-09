// SPDX-License-Identifier: MIT

#include "sx_classify.hpp"
#include "sx_project.hpp"

#include <algorithm>
#include <cctype>

namespace tessera::port_check {
namespace {

bool is_ident(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$';
}

// Index one past the end of the string, template or comment that starts at `i`, or `i` when none
// does.
std::size_t skip_literal(std::string_view text, std::size_t i) {
    const char c = text[i];
    if (c == '"' || c == '\'' || c == '`') {
        std::size_t j = i + 1;
        while (j < text.size() && text[j] != c) {
            j += text[j] == '\\' ? 2 : 1;
        }
        return std::min(j + 1, text.size());
    }
    if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
        const std::size_t end = text.find('\n', i);
        return end == std::string_view::npos ? text.size() : end;
    }
    if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
        const std::size_t end = text.find("*/", i + 2);
        return end == std::string_view::npos ? text.size() : end + 2;
    }
    return i;
}

// The index of the `}` that closes the `{` at `open`, or npos.
std::size_t match_brace(std::string_view text, std::size_t open) {
    int depth = 0;
    for (std::size_t i = open; i < text.size();) {
        const std::size_t skipped = skip_literal(text, i);
        if (skipped != i) {
            i = skipped;
            continue;
        }
        if (text[i] == '{') {
            ++depth;
        } else if (text[i] == '}' && --depth == 0) {
            return i;
        }
        ++i;
    }
    return std::string_view::npos;
}

std::string kebab(std::string_view stem) {
    std::string out;
    for (const char c : stem) {
        if (std::isalnum(static_cast<unsigned char>(c)) != 0) {
            if (std::isupper(static_cast<unsigned char>(c)) != 0 && !out.empty() &&
                out.back() != '-') {
                out.push_back('-');
            }
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        } else if (!out.empty() && out.back() != '-') {
            out.push_back('-');
        }
    }
    return out.empty() ? "sx" : out;
}

// True when the opening tag that contains `site_begin` already carries a className or style
// attribute.
bool tag_has_styling(std::string_view tsx, std::size_t site_begin) {
    const std::size_t open = tsx.rfind('<', site_begin);
    if (open == std::string_view::npos) {
        return false;
    }
    const std::string_view tag = tsx.substr(open, site_begin - open);
    const auto has = [&](std::string_view name) {
        for (std::size_t at = tag.find(name); at != std::string_view::npos;
             at = tag.find(name, at + 1)) {
            if ((at == 0 || !is_ident(tag[at - 1])) && at + name.size() < tag.size() &&
                tag[at + name.size()] == '=') {
                return true;
            }
        }
        return false;
    };
    return has("className") || has("style");
}

} // namespace

SxScan scan_sx_sites(std::string_view tsx) {
    SxScan scan;
    int line = 1;
    for (std::size_t i = 0; i < tsx.size();) {
        const std::size_t skipped = skip_literal(tsx, i);
        if (skipped != i) {
            line += static_cast<int>(std::count(tsx.begin() + static_cast<std::ptrdiff_t>(i),
                                                tsx.begin() + static_cast<std::ptrdiff_t>(skipped),
                                                '\n'));
            i = skipped;
            continue;
        }
        if (tsx[i] == '\n') {
            ++line;
        }
        if (tsx.compare(i, 4, "sx={") == 0 &&
            (i == 0 || (!is_ident(tsx[i - 1]) && tsx[i - 1] != '-'))) {
            const std::size_t close = match_brace(tsx, i + 3);
            if (close == std::string_view::npos) {
                ++scan.unbalanced;
                i += 4;
                continue;
            }
            SxSite site;
            site.begin = i;
            site.end = close + 1;
            site.value = std::string(tsx.substr(i + 4, close - (i + 4)));
            site.line = line;
            scan.sites.push_back(std::move(site));
            line += static_cast<int>(
                std::count(tsx.begin() + static_cast<std::ptrdiff_t>(i),
                           tsx.begin() + static_cast<std::ptrdiff_t>(close + 1), '\n'));
            i = close + 1;
            continue;
        }
        ++i;
    }
    return scan;
}

SxPortedFile port_sx_file(std::string_view tsx, std::string_view stem) {
    SxPortedFile out;
    const SxScan scan = scan_sx_sites(tsx);
    const std::string base = kebab(stem);
    std::size_t cursor = 0;
    std::size_t index = 0;
    for (const SxSite& site : scan.sites) {
        ++out.sites;
        SxOptions options;
        options.class_name = base + "-sx-" + std::to_string(++index);
        const SxResult result = classify_sx(site.value, options);
        if (!result.error.empty()) {
            ++out.unparsed;
            out.manual.push_back(std::string(stem) + ":" + std::to_string(site.line) +
                                 " sx: " + result.error);
            continue; // the attribute stays as written
        }
        out.text.append(tsx.substr(cursor, site.begin - cursor));
        out.text += "className=\"" + options.class_name + "\"";
        if (!result.style_attribute.empty()) {
            out.text += " " + result.style_attribute;
        }
        cursor = site.end;
        out.stylesheet += result.stylesheet;
        if (!out.stylesheet.empty() && out.stylesheet.back() != '\n') {
            out.stylesheet.push_back('\n');
        }
        for (const std::string& token : result.theme_tokens) {
            out.tokens.push_back(token);
        }
        for (const SxDiagnostic& item : result.manual) {
            out.manual.push_back(std::string(stem) + ":" + std::to_string(site.line) + " " +
                                 item.key + ": " + item.message);
        }
        if (tag_has_styling(tsx, site.begin)) {
            out.merge.push_back(site.line);
        }
    }
    out.text.append(tsx.substr(cursor));
    std::ranges::sort(out.tokens);
    out.tokens.erase(std::ranges::unique(out.tokens).begin(), out.tokens.end());
    return out;
}

} // namespace tessera::port_check
