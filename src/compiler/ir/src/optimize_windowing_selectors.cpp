// SPDX-License-Identifier: MIT

#include "optimize_windowing_selectors.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::ir::optimize::internal {
namespace {

constexpr std::string_view kStructural[] = {"nth-child",        "nth-last-child", "first-child",
                                            "last-child",       "only-child",     "nth-of-type",
                                            "nth-last-of-type", "first-of-type",  "last-of-type",
                                            "only-of-type",     "empty",          "has"};

std::string lower(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool is_ident(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-';
}

std::string strip_comments(std::string_view css) {
    std::string out;
    out.reserve(css.size());
    for (std::size_t i = 0; i < css.size(); ++i) {
        if (css[i] == '/' && i + 1 < css.size() && css[i + 1] == '*') {
            const std::size_t end = css.find("*/", i + 2);
            i = end == std::string_view::npos ? css.size() : end + 1;
            continue;
        }
        out += css[i];
    }
    return out;
}

// Index of the character after the group that opens at `open` (a '(', '[' or '{'), honouring
// strings and nesting; `text.size()` when it never closes.
std::size_t skip_group(std::string_view text, std::size_t open) {
    int depth = 0;
    for (std::size_t i = open; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '"' || c == '\'') {
            const std::size_t end = text.find(c, i + 1);
            i = end == std::string_view::npos ? text.size() : end;
        } else if (c == '(' || c == '[' || c == '{') {
            ++depth;
        } else if (c == ')' || c == ']' || c == '}') {
            if (--depth == 0) {
                return i + 1;
            }
        }
    }
    return text.size();
}

std::vector<std::string_view> split_top_level(std::string_view text, char separator) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '(' || c == '[') {
            i = skip_group(text, i) - 1;
        } else if (c == separator) {
            parts.push_back(text.substr(start, i - start));
            start = i + 1;
        }
    }
    parts.push_back(text.substr(start));
    return parts;
}

struct Compound {
    std::string text;
    char before = ' '; // the combinator that precedes it (' ', '>', '+', '~')
};

std::vector<Compound> split_compounds(std::string_view selector) {
    std::vector<Compound> out;
    std::string current;
    char pending = ' ';
    const auto flush = [&] {
        if (!current.empty()) {
            out.push_back(Compound{current, pending});
            current.clear();
            pending = ' ';
        }
    };
    for (std::size_t i = 0; i < selector.size(); ++i) {
        const char c = selector[i];
        if (c == '(' || c == '[') {
            const std::size_t end = skip_group(selector, i);
            current.append(selector.substr(i, end - i));
            i = end - 1;
        } else if (c == '>' || c == '+' || c == '~') {
            flush();
            pending = c;
        } else if (std::isspace(static_cast<unsigned char>(c)) != 0) {
            flush();
        } else {
            current += c;
        }
    }
    flush();
    return out;
}

struct Analysis {
    std::vector<std::string> classes;
    bool sensitive = false;
    std::vector<std::string> has_arguments; // the text inside each :has(...)
};

bool structural_name(std::string_view name) {
    return std::ranges::find(kStructural, name) != std::end(kStructural);
}

bool mentions_structural(std::string_view text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != ':' || (i + 1 < text.size() && text[i + 1] == ':')) {
            continue;
        }
        std::size_t end = i + 1;
        while (end < text.size() && is_ident(text[end])) {
            ++end;
        }
        if (structural_name(lower(text.substr(i + 1, end - i - 1)))) {
            return true;
        }
    }
    return false;
}

Analysis analyze(std::string_view compound) {
    Analysis out;
    for (std::size_t i = 0; i < compound.size(); ++i) {
        const char c = compound[i];
        if (c == '[') {
            i = skip_group(compound, i) - 1;
        } else if (c == '.') {
            std::size_t end = i + 1;
            while (end < compound.size() && is_ident(compound[end])) {
                ++end;
            }
            out.classes.emplace_back(compound.substr(i + 1, end - i - 1));
            i = end - 1;
        } else if (c == ':' && i + 1 < compound.size() && compound[i + 1] != ':') {
            std::size_t end = i + 1;
            while (end < compound.size() && is_ident(compound[end])) {
                ++end;
            }
            const std::string name = lower(compound.substr(i + 1, end - i - 1));
            std::string_view argument;
            if (end < compound.size() && compound[end] == '(') {
                const std::size_t close = skip_group(compound, end);
                argument = compound.substr(end + 1, close - end - 2);
                end = close;
            }
            if (structural_name(name)) {
                out.sensitive = true;
            }
            if (name == "has") {
                out.has_arguments.emplace_back(argument);
            } else if (!argument.empty() && mentions_structural(argument)) {
                out.sensitive = true; // :not(:first-child), :is(:nth-child(2)), ...
            }
            i = end - 1;
        } else if (c == ':') {
            ++i; // a pseudo-element
        }
    }
    return out;
}

void scan_selector(std::string_view selector, std::string_view whole, bool inside_has,
                   std::vector<SiblingSensitive>& out);

void scan_list(std::string_view list, bool inside_has, std::vector<SiblingSensitive>& out) {
    for (const std::string_view selector : split_top_level(list, ',')) {
        scan_selector(selector, selector, inside_has, out);
    }
}

void scan_selector(std::string_view selector, std::string_view whole, bool inside_has,
                   std::vector<SiblingSensitive>& out) {
    const std::vector<Compound> compounds = split_compounds(selector);
    const std::string text(whole);
    for (std::size_t i = 0; i < compounds.size(); ++i) {
        const Analysis analysis = analyze(compounds[i].text);
        const bool sibling = compounds[i].before == '+' || compounds[i].before == '~' ||
                             (i + 1 < compounds.size() &&
                              (compounds[i + 1].before == '+' || compounds[i + 1].before == '~'));
        if (analysis.sensitive || sibling || inside_has || !analysis.has_arguments.empty()) {
            out.push_back(SiblingSensitive{analysis.classes, text});
        }
        for (const std::string& argument : analysis.has_arguments) {
            scan_list(argument, true, out);
        }
    }
}

} // namespace

std::vector<SiblingSensitive> sibling_sensitive_selectors(std::string_view css_text) {
    const std::string css = strip_comments(css_text);
    std::vector<SiblingSensitive> out;
    std::size_t i = 0;
    while (i < css.size()) {
        const std::size_t brace = css.find('{', i);
        const std::size_t semi = css.find(';', i);
        if (semi != std::string::npos && (brace == std::string::npos || semi < brace)) {
            i = semi + 1; // @import, @charset, @layer a, b;
            continue;
        }
        if (brace == std::string::npos) {
            break;
        }
        std::string_view prelude = std::string_view(css).substr(i, brace - i);
        while (!prelude.empty() &&
               (prelude.front() == '}' ||
                std::isspace(static_cast<unsigned char>(prelude.front())) != 0)) {
            prelude.remove_prefix(1);
        }
        if (!prelude.empty() && prelude.front() == '@') {
            std::size_t end = 1;
            while (end < prelude.size() && is_ident(prelude[end])) {
                ++end;
            }
            const std::string name = lower(prelude.substr(1, end - 1));
            const bool nests = name == "media" || name == "supports" || name == "layer" ||
                               name == "container" || name == "scope" || name == "document" ||
                               name == "starting-style";
            // A grouping rule's body holds more rules: scan inside it. Any other at-rule body
            // (keyframes, font-face, property) holds none.
            i = nests ? brace + 1 : skip_group(css, brace);
            continue;
        }
        scan_list(prelude, false, out);
        i = skip_group(css, brace);
        // A closing brace of a grouping at-rule is consumed by the loop as an empty prelude.
        while (i < css.size() &&
               (css[i] == '}' || std::isspace(static_cast<unsigned char>(css[i])) != 0)) {
            ++i;
        }
    }
    return out;
}

} // namespace tessera::compiler::ir::optimize::internal
