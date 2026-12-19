// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/text/counters.hpp"
#include "tessera/ui/style/text/list_style.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <system_error>
#include <utility>

namespace tessera::ui::style {
namespace {

using tessera::detail::lower;
using tessera::detail::trim;

bool parse_integer(std::string_view text, std::int32_t& out) {
    if (text.empty()) {
        return false;
    }
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto [stop, error] = std::from_chars(begin, end, out);
    return error == std::errc{} && stop == end;
}

bool is_reserved_counter_name(std::string_view name) {
    const std::string word = lower(name);
    return word == "none" || word == "initial" || word == "inherit" || word == "unset" ||
           word == "revert" || word == "revert-layer";
}

// Splits on whitespace. The caller has already trimmed.
std::vector<std::string_view> words_of(std::string_view text) {
    std::vector<std::string_view> words;
    std::size_t pos = 0;
    while (pos < text.size()) {
        while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos])) != 0) {
            ++pos;
        }
        const std::size_t start = pos;
        while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos])) == 0) {
            ++pos;
        }
        if (pos > start) {
            words.push_back(text.substr(start, pos - start));
        }
    }
    return words;
}

// --- content ---

struct ContentParser {
    std::string_view text;
    std::size_t pos = 0;

    void skip_space() {
        while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos])) != 0) {
            ++pos;
        }
    }

    bool at_end() {
        skip_space();
        return pos >= text.size();
    }

    // Reads a quoted string, appending its unescaped contents. A backslash escapes the next byte;
    // an escaped newline continues the line, as CSS allows.
    bool read_string(std::string& out) {
        const char quote = text[pos++];
        while (pos < text.size()) {
            const char c = text[pos++];
            if (c == quote) {
                return true;
            }
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos >= text.size()) {
                return false;
            }
            const char escaped = text[pos++];
            if (escaped == '\n') {
                continue;
            }
            out.push_back(escaped);
        }
        return false;
    }

    // Reads `name(args)` text, returning the lower-cased name and the raw argument span.
    bool read_function(std::string& name, std::string_view& arguments) {
        const std::size_t start = pos;
        while (pos < text.size()) {
            const char c = text[pos];
            if (c == '(') {
                break;
            }
            if (!(std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_')) {
                return false;
            }
            ++pos;
        }
        if (pos >= text.size() || text[pos] != '(') {
            return false;
        }
        name = lower(text.substr(start, pos - start));
        ++pos;
        const std::size_t args_start = pos;
        int depth = 1;
        char quote = '\0';
        while (pos < text.size()) {
            const char c = text[pos];
            if (quote != '\0') {
                if (c == '\\' && pos + 1 < text.size()) {
                    pos += 2;
                    continue;
                }
                if (c == quote) {
                    quote = '\0';
                }
                ++pos;
                continue;
            }
            if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '(') {
                ++depth;
            } else if (c == ')') {
                --depth;
                if (depth == 0) {
                    arguments = text.substr(args_start, pos - args_start);
                    ++pos;
                    return true;
                }
            }
            ++pos;
        }
        return false;
    }
};

// Splits function arguments on commas at the top level (outside strings and nested functions).
std::vector<std::string_view> split_arguments(std::string_view arguments) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    int depth = 0;
    char quote = '\0';
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const char c = arguments[i];
        if (quote != '\0') {
            if (c == '\\' && i + 1 < arguments.size()) {
                ++i;
                continue;
            }
            if (c == quote) {
                quote = '\0';
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '(') {
            ++depth;
        } else if (c == ')') {
            --depth;
        } else if (c == ',' && depth == 0) {
            parts.push_back(trim(arguments.substr(start, i - start)));
            start = i + 1;
        }
    }
    parts.push_back(trim(arguments.substr(start)));
    return parts;
}

bool read_argument_string(std::string_view argument, std::string& out) {
    const std::string_view text = trim(argument);
    if (text.size() < 2 || (text.front() != '"' && text.front() != '\'')) {
        return false;
    }
    ContentParser parser{text};
    return parser.read_string(out) && parser.at_end();
}

std::optional<std::string> format_counter_function(std::string_view arguments,
                                                   const CounterLookup& counters, bool path) {
    const std::vector<std::string_view> parts = split_arguments(arguments);
    const std::size_t wanted = path ? 2 : 1;
    if (parts.size() < wanted || parts.size() > wanted + 1) {
        return std::nullopt;
    }
    const std::string name(trim(parts[0]));
    if (name.empty()) {
        return std::nullopt;
    }
    std::string separator;
    std::string_view style = "decimal";
    if (path) {
        if (!read_argument_string(parts[1], separator)) {
            return std::nullopt;
        }
        if (parts.size() == 3) {
            style = trim(parts[2]);
        }
    } else if (parts.size() == 2) {
        style = trim(parts[1]);
    }
    const ListStyleType type = parse_list_style_type(style).value_or(ListStyleType::Decimal);
    if (!path) {
        return counter_text(counters.value(name).value_or(0), style);
    }
    std::string joined;
    const std::vector<std::int32_t> values = counters.values(name);
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) {
            joined += separator;
        }
        std::string formatted = format_counter_number(type, values[i]);
        if (formatted.empty()) {
            formatted = std::to_string(values[i]);
        }
        joined += formatted;
    }
    return joined;
}

class EmptyLookup final : public CounterLookup {
public:
    [[nodiscard]] std::optional<std::int32_t> value(std::string_view) const override {
        return std::nullopt;
    }
    [[nodiscard]] std::vector<std::int32_t> values(std::string_view) const override {
        return {};
    }
};

} // namespace

std::optional<std::vector<CounterValue>> parse_counter_values(std::string_view value) {
    const std::string_view text = trim(value);
    std::vector<CounterValue> result;
    if (text.empty() || lower(text) == "none") {
        return result;
    }
    const std::vector<std::string_view> words = words_of(text);
    std::size_t index = 0;
    while (index < words.size()) {
        const std::string_view name = words[index++];
        std::int32_t number = 0;
        if (parse_integer(name, number) || is_reserved_counter_name(name)) {
            return std::nullopt;
        }
        std::int32_t count = 0;
        bool have_count = false;
        if (index < words.size()) {
            std::int32_t candidate = 0;
            if (parse_integer(words[index], candidate)) {
                count = candidate;
                have_count = true;
                ++index;
            }
        }
        result.push_back(CounterValue{std::string(name), count, have_count});
    }
    return result;
}

void CounterScope::reset_value(std::string_view value, std::size_t depth) {
    const auto parsed = parse_counter_values(value);
    if (!parsed) {
        return;
    }
    for (const CounterValue& counter : *parsed) {
        stack_.push_back(CounterInstance{counter.name, counter.value, depth});
    }
}

void CounterScope::apply(std::string_view reset, std::string_view set, std::string_view increment,
                         std::size_t depth) {
    reset_value(reset, depth);
    set_value(set, depth);
    increment_value(increment, depth);
}

void CounterScope::set_value(std::string_view value, std::size_t depth) {
    const auto parsed = parse_counter_values(value);
    if (!parsed) {
        return;
    }
    for (const CounterValue& counter : *parsed) {
        CounterInstance* existing = find(counter.name);
        if (existing != nullptr) {
            existing->value = counter.value;
        } else {
            stack_.push_back(CounterInstance{counter.name, counter.value, depth});
        }
    }
}

void CounterScope::increment_value(std::string_view value, std::size_t depth) {
    const auto parsed = parse_counter_values(value);
    if (!parsed) {
        return;
    }
    for (const CounterValue& counter : *parsed) {
        const std::int32_t amount = counter.explicit_value ? counter.value : 1;
        CounterInstance* existing = find(counter.name);
        if (existing == nullptr) {
            stack_.push_back(CounterInstance{counter.name, amount, depth});
        } else {
            existing->value += amount;
        }
    }
}

CounterInstance* CounterScope::find(std::string_view name) {
    for (std::size_t i = stack_.size(); i-- > 0;) {
        if (stack_[i].name == name) {
            return &stack_[i];
        }
    }
    return nullptr;
}

void CounterScope::pop_depth(std::size_t depth) {
    while (!stack_.empty() && stack_.back().scope_depth > depth) {
        stack_.pop_back();
    }
}

void CounterScope::pop_scope(std::size_t depth) {
    std::erase_if(
        stack_, [depth](const CounterInstance& instance) { return instance.scope_depth == depth; });
}

std::optional<std::int32_t> CounterScope::value(std::string_view name) const {
    for (std::size_t i = stack_.size(); i-- > 0;) {
        if (stack_[i].name == name) {
            return stack_[i].value;
        }
    }
    return std::nullopt;
}

std::vector<std::int32_t> CounterScope::values(std::string_view name) const {
    std::vector<std::int32_t> values;
    for (const CounterInstance& instance : stack_) {
        if (instance.name == name) {
            values.push_back(instance.value);
        }
    }
    return values;
}

std::optional<std::int32_t> SnapshotLookup::value(std::string_view name) const {
    for (std::size_t i = instances_.size(); i-- > 0;) {
        if (instances_[i].name == name) {
            return instances_[i].value;
        }
    }
    return std::nullopt;
}

std::vector<std::int32_t> SnapshotLookup::values(std::string_view name) const {
    std::vector<std::int32_t> values;
    for (const CounterInstance& instance : instances_) {
        if (instance.name == name) {
            values.push_back(instance.value);
        }
    }
    return values;
}

std::string counter_text(std::int32_t value, std::string_view style) {
    const ListStyleType type = parse_list_style_type(style).value_or(ListStyleType::Decimal);
    std::string text = format_counter_number(type, value);
    return text.empty() ? std::to_string(value) : text;
}

std::optional<std::string> resolve_content(std::string_view content,
                                           const CounterLookup& counters) {
    const std::string_view text = trim(content);
    if (text.empty()) {
        return std::nullopt;
    }
    const std::string word = lower(text);
    if (word == "normal") {
        return std::nullopt;
    }
    if (word == "none") {
        return std::string();
    }
    ContentParser parser{text};
    std::string out;
    while (!parser.at_end()) {
        const char c = parser.text[parser.pos];
        if (c == '"' || c == '\'') {
            if (!parser.read_string(out)) {
                return std::nullopt;
            }
            continue;
        }
        std::string function;
        std::string_view arguments;
        if (!parser.read_function(function, arguments)) {
            return std::nullopt;
        }
        std::optional<std::string> piece;
        if (function == "counter") {
            piece = format_counter_function(arguments, counters, false);
        } else if (function == "counters") {
            piece = format_counter_function(arguments, counters, true);
        }
        if (!piece) {
            return std::nullopt;
        }
        out += *piece;
    }
    return out;
}

bool is_supported_content(std::string_view value) {
    EmptyLookup empty;
    return resolve_content(value, empty).has_value() || lower(trim(value)) == "normal";
}

} // namespace tessera::ui::style
