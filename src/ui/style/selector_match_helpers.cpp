// SPDX-License-Identifier: MIT

#include "selector_match_helpers.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/selector_match.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <string>
#include <string_view>
#include <system_error>

namespace tessera::ui::style::detail {

using tessera::detail::lower;

const AttributeView* find_attribute(const StyleNode& node, std::string_view name) {
    for (const AttributeView& attribute : node.attributes()) {
        if (attribute.name == name) {
            return &attribute;
        }
    }
    return nullptr;
}

bool equals(std::string_view lhs, std::string_view rhs, bool case_insensitive) {
    if (!case_insensitive) {
        return lhs == rhs;
    }
    return lower(lhs) == lower(rhs);
}

bool starts_with(std::string_view value, std::string_view prefix, bool case_insensitive) {
    if (prefix.size() > value.size()) {
        return false;
    }
    return equals(value.substr(0, prefix.size()), prefix, case_insensitive);
}

bool ends_with(std::string_view value, std::string_view suffix, bool case_insensitive) {
    if (suffix.size() > value.size()) {
        return false;
    }
    return equals(value.substr(value.size() - suffix.size()), suffix, case_insensitive);
}

bool contains_word(std::string_view value, std::string_view word, bool case_insensitive) {
    std::size_t start = 0;
    while (start < value.size()) {
        while (start < value.size() &&
               std::isspace(static_cast<unsigned char>(value[start])) != 0) {
            ++start;
        }
        std::size_t end = start;
        while (end < value.size() && std::isspace(static_cast<unsigned char>(value[end])) == 0) {
            ++end;
        }
        if (equals(value.substr(start, end - start), word, case_insensitive)) {
            return true;
        }
        start = end;
    }
    return false;
}

bool match_attribute(const AttributeSelector& selector, const StyleNode& node) {
    const AttributeView* attribute = find_attribute(node, selector.name);
    if (selector.op == AttributeOperator::Exists) {
        return attribute != nullptr;
    }
    if (attribute == nullptr) {
        return false;
    }

    switch (selector.op) {
    case AttributeOperator::Equals:
        return equals(attribute->value, selector.value, selector.case_insensitive);
    case AttributeOperator::Includes:
        return contains_word(attribute->value, selector.value, selector.case_insensitive);
    case AttributeOperator::Dash:
        return equals(attribute->value, selector.value, selector.case_insensitive) ||
               (attribute->value.size() > selector.value.size() &&
                equals(attribute->value.substr(0, selector.value.size()), selector.value,
                       selector.case_insensitive) &&
                attribute->value[selector.value.size()] == '-');
    case AttributeOperator::Prefix:
        return starts_with(attribute->value, selector.value, selector.case_insensitive);
    case AttributeOperator::Suffix:
        return ends_with(attribute->value, selector.value, selector.case_insensitive);
    case AttributeOperator::Substring:
        if (selector.case_insensitive) {
            return lower(attribute->value).find(lower(selector.value)) != std::string::npos;
        }
        return attribute->value.find(selector.value) != std::string_view::npos;
    case AttributeOperator::Exists:
        return true;
    }
    return false;
}

bool parse_int(std::string_view text, int& value) {
    if (!text.empty() && text.front() == '+') {
        text.remove_prefix(1);
    }
    if (text.empty()) {
        return false;
    }
    const char* first = text.data();
    const char* last = text.data() + text.size();
    const auto result = std::from_chars(first, last, value);
    return result.ec == std::errc{} && result.ptr == last;
}

bool parse_nth(std::string_view argument, int& a, int& b) {
    std::string compact;
    for (const char c : argument) {
        if (std::isspace(static_cast<unsigned char>(c)) == 0) {
            compact.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }
    if (compact.empty()) {
        return false;
    }
    if (compact == "odd") {
        a = 1;
        b = 1;
        return true;
    }
    if (compact == "even") {
        a = 2;
        b = 0;
        return true;
    }

    const std::size_t n = compact.find('n');
    if (n == std::string::npos) {
        a = 0;
        return parse_int(compact, b);
    }

    const std::string_view a_text(compact.data(), n);
    if (a_text.empty() || a_text == "+") {
        a = 1;
    } else if (a_text == "-") {
        a = -1;
    } else if (!parse_int(a_text, a)) {
        return false;
    }

    const std::string_view rest(compact.data() + n + 1, compact.size() - n - 1);
    if (rest.empty()) {
        b = 0;
        return true;
    }
    return parse_int(rest, b);
}

bool matches_nth(int a, int b, int index) {
    if (a == 0) {
        return index == b;
    }
    const int difference = index - b;
    if (a > 0 && difference < 0) {
        return false;
    }
    if (a < 0 && difference > 0) {
        return false;
    }
    return difference % a == 0;
}

int child_index(const StyleNode& node) {
    if (node.parent == nullptr) {
        return -1;
    }
    const auto& siblings = node.parent->children();
    for (std::size_t i = 0; i < siblings.size(); ++i) {
        if (siblings[i] == &node) {
            return static_cast<int>(i) + 1;
        }
    }
    return -1;
}

bool is_first_of_type(const StyleNode& node) {
    if (node.parent == nullptr) {
        return false;
    }
    for (const StyleNode* sibling : node.parent->children()) {
        if (sibling == &node) {
            return true;
        }
        if (sibling->tag == node.tag) {
            return false;
        }
    }
    return false;
}

bool is_last_of_type(const StyleNode& node) {
    if (node.parent == nullptr) {
        return false;
    }
    bool seen = false;
    for (const StyleNode* sibling : node.parent->children()) {
        if (sibling == &node) {
            seen = true;
        } else if (seen && sibling->tag == node.tag) {
            return false;
        }
    }
    return seen;
}

} // namespace tessera::ui::style::detail
