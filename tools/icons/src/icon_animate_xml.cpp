// SPDX-License-Identifier: MIT
//
// The reader of an icon body's XML.

#include "icon_animate_parse.hpp"

#include <algorithm>

namespace tessera::icons::detail {
namespace {

[[nodiscard]] bool is_space(char c) {
    return c == ' ' || c == '\n' || c == '\t' || c == '\r';
}

} // namespace

std::string Element::attribute(std::string_view key) const {
    for (const auto& [attribute_name, value] : attributes) {
        if (attribute_name == key) {
            return value;
        }
    }
    return {};
}

bool Element::has(std::string_view key) const {
    return std::ranges::any_of(attributes, [key](const auto& a) { return a.first == key; });
}

std::optional<Element> parse_body(std::string_view body) {
    Element root;
    std::vector<Element> open{root};
    std::size_t at = 0;
    while (true) {
        const std::size_t begin = body.find('<', at);
        if (begin == std::string_view::npos) {
            break;
        }
        const std::size_t end = body.find('>', begin);
        if (end == std::string_view::npos) {
            return std::nullopt;
        }
        std::string_view tag = body.substr(begin + 1, end - begin - 1);
        at = end + 1;
        if (tag.starts_with('/')) {
            if (open.size() < 2 || open.back().name != tag.substr(1)) {
                return std::nullopt;
            }
            Element done = std::move(open.back());
            open.pop_back();
            open.back().children.push_back(std::move(done));
            continue;
        }
        const bool self_closing = tag.ends_with('/');
        if (self_closing) {
            tag.remove_suffix(1);
        }
        std::size_t i = std::min(tag.find_first_of(" \n\t\r"), tag.size());
        Element element;
        element.name = std::string(tag.substr(0, i));
        while (i < tag.size()) {
            if (is_space(tag[i])) {
                ++i;
                continue;
            }
            const std::size_t equals = tag.find("=\"", i);
            const std::size_t quote =
                equals == std::string_view::npos ? equals : tag.find('"', equals + 2);
            if (quote == std::string_view::npos) {
                return std::nullopt;
            }
            const std::string_view value = tag.substr(equals + 2, quote - equals - 2);
            // These would end a TSX string or a CSS block early.
            if (value.find_first_of("{}<>\\") != std::string_view::npos) {
                return std::nullopt;
            }
            element.attributes.emplace_back(std::string(tag.substr(i, equals - i)),
                                            std::string(value));
            i = quote + 1;
        }
        if (self_closing) {
            open.back().children.push_back(std::move(element));
        } else {
            open.push_back(std::move(element));
        }
    }
    if (open.size() != 1) {
        return std::nullopt;
    }
    return std::move(open.front());
}

} // namespace tessera::icons::detail
