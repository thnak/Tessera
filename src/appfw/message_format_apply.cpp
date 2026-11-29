// SPDX-License-Identifier: MIT
//
// ICU MessageFormat subset: formatting from the parsed tree (docs/design/message-format.md).

#include "message_format_tree.hpp"
#include "tessera/appfw/message_format.hpp"
#include "tessera/appfw/plural_rules.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::appfw {
namespace {

using namespace message_format_detail;

std::string number_text(double value) {
    std::array<char, 40> buffer{};
    if (value == std::floor(value) && std::fabs(value) < 1e15) {
        const auto [end, ec] = std::to_chars(buffer.data(), buffer.data() + buffer.size(),
                                             static_cast<std::int64_t>(value));
        return ec == std::errc{} ? std::string(buffer.data(), end) : std::string();
    }
    const auto [end, ec] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    return ec == std::errc{} ? std::string(buffer.data(), end) : std::string();
}

const MessageValue* find_argument(std::span<const MessageArgument> arguments,
                                  std::string_view name) noexcept {
    for (const MessageArgument& argument : arguments) {
        if (argument.name == name) {
            return &argument.value;
        }
    }
    return nullptr;
}

double as_number(const MessageValue& value) noexcept {
    if (const auto* integer = std::get_if<std::int64_t>(&value)) {
        return static_cast<double>(*integer);
    }
    return std::get<double>(value);
}

struct Formatter {
    std::string_view locale;
    std::span<const MessageArgument> arguments;
    std::string out;
    MessageError error;
    bool failed = false;

    bool fail(MessageErrorCode code, std::string_view name) {
        error = MessageError{code, 0, std::string(name)};
        failed = true;
        return false;
    }

    // `pound` is the (offset-adjusted) number a `#` prints inside the nearest enclosing plural.
    bool run(const std::vector<Node>& nodes, const std::string* pound) {
        for (const Node& node : nodes) {
            switch (node.kind) {
            case NodeKind::Text:
                out += node.text;
                break;
            case NodeKind::Pound:
                if (pound != nullptr) {
                    out += *pound;
                }
                break;
            case NodeKind::Argument:
            case NodeKind::Number:
            case NodeKind::DateTime:
                if (!simple(node)) {
                    return false;
                }
                break;
            case NodeKind::Plural:
                if (!plural(node)) {
                    return false;
                }
                break;
            case NodeKind::Select:
                if (!select(node, pound)) {
                    return false;
                }
                break;
            }
        }
        return true;
    }

    bool simple(const Node& node) {
        const MessageValue* value = find_argument(arguments, node.text);
        if (value == nullptr) {
            return fail(MessageErrorCode::MissingArgument, node.text);
        }
        if (const auto* text = std::get_if<std::string_view>(value)) {
            if (node.kind != NodeKind::Argument) {
                return fail(MessageErrorCode::ArgumentTypeMismatch, node.text);
            }
            out += *text;
            return true;
        }
        if (node.kind == NodeKind::Number) {
            out += format_number(node.number, locale, as_number(*value));
            return true;
        }
        if (node.kind == NodeKind::DateTime) {
            if (!format_date_time(node.datetime, locale, as_number(*value), out)) {
                return fail(MessageErrorCode::ArgumentTypeMismatch, node.text);
            }
            return true;
        }
        out += number_text(as_number(*value));
        return true;
    }

    bool plural(const Node& node) {
        const MessageValue* value = find_argument(arguments, node.text);
        if (value == nullptr) {
            return fail(MessageErrorCode::MissingArgument, node.text);
        }
        if (std::holds_alternative<std::string_view>(*value)) {
            return fail(MessageErrorCode::ArgumentTypeMismatch, node.text);
        }
        const double raw = as_number(*value);
        const double adjusted = raw - node.offset;
        const std::string_view category =
            plural_category_name(plural_category(locale, adjusted, node.ordinal));
        // An exact `=N` branch beats a category keyword, whatever the written order; `other` is the
        // fallback the parser guarantees exists.
        const Branch* chosen = nullptr;
        for (const Branch& branch : node.branches) {
            if (branch.exact && branch.exact_value == raw) {
                chosen = &branch;
                break;
            }
        }
        for (const Branch& branch : node.branches) {
            if (chosen != nullptr) {
                break;
            }
            if (!branch.exact && branch.selector == category) {
                chosen = &branch;
            }
        }
        for (const Branch& branch : node.branches) {
            if (chosen == nullptr && branch.selector == "other") {
                chosen = &branch;
            }
        }
        const std::string pound = number_text(adjusted);
        return run(chosen->body, &pound);
    }

    bool select(const Node& node, const std::string* pound) {
        const MessageValue* value = find_argument(arguments, node.text);
        if (value == nullptr) {
            return fail(MessageErrorCode::MissingArgument, node.text);
        }
        const auto* key = std::get_if<std::string_view>(value);
        if (key == nullptr) {
            return fail(MessageErrorCode::ArgumentTypeMismatch, node.text);
        }
        const Branch* other = nullptr;
        for (const Branch& branch : node.branches) {
            if (branch.selector == *key) {
                return run(branch.body, pound);
            }
            if (branch.selector == "other") {
                other = &branch;
            }
        }
        return run(other->body, pound);
    }
};

} // namespace

std::expected<std::string, MessageError>
ParsedMessage::format(std::string_view locale, std::span<const MessageArgument> arguments) const {
    Formatter formatter{locale, arguments, {}, {}, false};
    if (!formatter.run(impl_->nodes, nullptr)) {
        return std::unexpected(std::move(formatter.error));
    }
    return std::move(formatter.out);
}

} // namespace tessera::appfw
