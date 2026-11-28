// SPDX-License-Identifier: MIT
//
// ICU MessageFormat subset: parser and formatter (docs/design/message-format.md).

#include "tessera/appfw/message_format.hpp"

#include "tessera/appfw/plural_rules.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::appfw {
namespace {

enum class NodeKind : std::uint8_t { Text, Argument, Number, Plural, Select, Pound };

struct Branch;

struct Node {
    NodeKind kind = NodeKind::Text;
    std::string text; // Text: the literal; otherwise the argument name
    bool ordinal = false;
    double offset = 0.0;
    std::vector<Branch> branches;
};

struct Branch {
    std::string selector;
    bool exact = false;
    double exact_value = 0.0;
    std::vector<Node> body;
};

bool is_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

class Parser {
public:
    explicit Parser(std::string_view pattern) : in_(pattern) {}

    std::expected<std::vector<Node>, MessageError> run() {
        if (in_.size() > ParsedMessage::kMaxPatternBytes) {
            return fail(MessageErrorCode::TooLarge);
        }
        std::vector<Node> nodes;
        if (!sequence(nodes, 0, false, false)) {
            return std::unexpected(std::move(error_));
        }
        return nodes;
    }

private:
    std::unexpected<MessageError> fail(MessageErrorCode code, std::string argument = {}) {
        return std::unexpected(MessageError{code, pos_, std::move(argument)});
    }

    bool set_error(MessageErrorCode code, std::string argument = {}) {
        error_ = MessageError{code, pos_, std::move(argument)};
        return false;
    }

    bool at_end() const noexcept {
        return pos_ >= in_.size();
    }

    void skip_space() {
        while (!at_end() && is_space(in_[pos_])) {
            ++pos_;
        }
    }

    static void add_text(std::vector<Node>& nodes, char c) {
        if (nodes.empty() || nodes.back().kind != NodeKind::Text) {
            nodes.push_back(Node{NodeKind::Text, {}, false, 0.0, {}});
        }
        nodes.back().text.push_back(c);
    }

    // Parses until end of input, or until an unconsumed `}` when `nested`.
    bool sequence(std::vector<Node>& nodes, std::size_t depth, bool nested, bool in_plural) {
        if (depth > ParsedMessage::kMaxDepth) {
            return set_error(MessageErrorCode::TooDeep);
        }
        while (!at_end()) {
            const char c = in_[pos_];
            if (c == '\'') {
                quote(nodes, in_plural);
            } else if (c == '{') {
                ++pos_;
                if (!argument(nodes, depth, in_plural)) {
                    return false;
                }
            } else if (c == '}') {
                if (nested) {
                    return true;
                }
                return set_error(MessageErrorCode::UnbalancedBrace);
            } else if (c == '#' && in_plural) {
                ++pos_;
                nodes.push_back(Node{NodeKind::Pound, {}, false, 0.0, {}});
            } else {
                add_text(nodes, c);
                ++pos_;
            }
            if (++count_ > ParsedMessage::kMaxNodes) {
                return set_error(MessageErrorCode::TooLarge);
            }
        }
        if (nested) {
            return set_error(MessageErrorCode::UnbalancedBrace);
        }
        return true;
    }

    // ICU's default apostrophe mode: `''` is one apostrophe; an apostrophe before `{`, `}` (and `#`
    // inside a plural) opens a quoted run that ends at the next lone apostrophe; any other
    // apostrophe is literal.
    void quote(std::vector<Node>& nodes, bool in_plural) {
        const char next = pos_ + 1 < in_.size() ? in_[pos_ + 1] : '\0';
        if (next == '\'') {
            add_text(nodes, '\'');
            pos_ += 2;
            return;
        }
        if (next == '{' || next == '}' || (in_plural && next == '#')) {
            ++pos_;
            while (!at_end()) {
                if (in_[pos_] == '\'') {
                    if (pos_ + 1 < in_.size() && in_[pos_ + 1] == '\'') {
                        add_text(nodes, '\'');
                        pos_ += 2;
                        continue;
                    }
                    ++pos_;
                    return;
                }
                add_text(nodes, in_[pos_]);
                ++pos_;
            }
            return;
        }
        add_text(nodes, '\'');
        ++pos_;
    }

    std::string_view word() {
        const std::size_t start = pos_;
        while (!at_end() && !is_space(in_[pos_]) && in_[pos_] != ',' && in_[pos_] != '{' &&
               in_[pos_] != '}') {
            ++pos_;
        }
        return in_.substr(start, pos_ - start);
    }

    bool argument(std::vector<Node>& nodes, std::size_t depth, bool in_plural) {
        skip_space();
        const std::string_view name = word();
        if (name.empty()) {
            return set_error(MessageErrorCode::ExpectedArgumentName);
        }
        skip_space();
        if (at_end()) {
            return set_error(MessageErrorCode::UnbalancedBrace);
        }
        if (in_[pos_] == '}') {
            ++pos_;
            nodes.push_back(Node{NodeKind::Argument, std::string(name), false, 0.0, {}});
            return true;
        }
        if (in_[pos_] != ',') {
            return set_error(MessageErrorCode::UnbalancedBrace);
        }
        ++pos_;
        skip_space();
        const std::string_view type = word();
        skip_space();
        Node node;
        node.text = std::string(name);
        if (type == "number") {
            node.kind = NodeKind::Number;
            if (at_end() || in_[pos_] != '}') {
                // `{n, number, <style>}` needs locale data; reject instead of ignoring the style.
                return set_error(MessageErrorCode::UnknownArgumentType, "number style");
            }
            ++pos_;
            nodes.push_back(std::move(node));
            return true;
        }
        if (type != "plural" && type != "selectordinal" && type != "select") {
            return set_error(MessageErrorCode::UnknownArgumentType, std::string(type));
        }
        node.kind = type == "select" ? NodeKind::Select : NodeKind::Plural;
        node.ordinal = type == "selectordinal";
        if (at_end() || in_[pos_] != ',') {
            return set_error(MessageErrorCode::ExpectedBranch, node.text);
        }
        ++pos_;
        if (!branches(node, depth, node.kind == NodeKind::Plural || in_plural)) {
            return false;
        }
        nodes.push_back(std::move(node));
        return true;
    }

    bool branches(Node& node, std::size_t depth, bool in_plural) {
        const bool plural = node.kind == NodeKind::Plural;
        bool has_other = false;
        skip_space();
        if (plural && in_.substr(pos_, 7) == "offset:") {
            pos_ += 7;
            skip_space();
            const std::string_view digits = word();
            std::int64_t offset = 0;
            const auto [end, ec] =
                std::from_chars(digits.data(), digits.data() + digits.size(), offset);
            if (ec != std::errc{} || end != digits.data() + digits.size() || offset < 0) {
                return set_error(MessageErrorCode::InvalidOffset, node.text);
            }
            node.offset = static_cast<double>(offset);
        }
        for (;;) {
            skip_space();
            if (at_end()) {
                return set_error(MessageErrorCode::UnbalancedBrace);
            }
            if (in_[pos_] == '}') {
                ++pos_;
                break;
            }
            Branch branch;
            branch.selector = std::string(word());
            if (branch.selector.empty()) {
                return set_error(MessageErrorCode::ExpectedBranch, node.text);
            }
            if (!selector_valid(branch, plural)) {
                return set_error(MessageErrorCode::InvalidSelector, branch.selector);
            }
            for (const Branch& other : node.branches) {
                if (other.selector == branch.selector) {
                    return set_error(MessageErrorCode::DuplicateSelector, branch.selector);
                }
            }
            skip_space();
            if (at_end() || in_[pos_] != '{') {
                return set_error(MessageErrorCode::ExpectedBranch, branch.selector);
            }
            ++pos_;
            if (!sequence(branch.body, depth + 1, true, in_plural)) {
                return false;
            }
            ++pos_; // the closing brace `sequence` left unconsumed
            has_other = has_other || branch.selector == "other";
            node.branches.push_back(std::move(branch));
        }
        if (!has_other) {
            return set_error(MessageErrorCode::MissingOtherBranch, node.text);
        }
        return true;
    }

    static bool selector_valid(Branch& branch, bool plural) {
        if (!plural) {
            return true;
        }
        const std::string& s = branch.selector;
        if (s.size() > 1 && s.front() == '=') {
            std::int64_t value = 0;
            const auto [end, ec] = std::from_chars(s.data() + 1, s.data() + s.size(), value);
            if (ec != std::errc{} || end != s.data() + s.size()) {
                return false;
            }
            branch.exact = true;
            branch.exact_value = static_cast<double>(value);
            return true;
        }
        return s == "zero" || s == "one" || s == "two" || s == "few" || s == "many" ||
               s == "other";
    }

    std::string_view in_;
    std::size_t pos_ = 0;
    std::size_t count_ = 0;
    MessageError error_;
};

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
            if (node.kind == NodeKind::Number) {
                return fail(MessageErrorCode::ArgumentTypeMismatch, node.text);
            }
            out += *text;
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

struct ParsedMessage::Impl {
    std::vector<Node> nodes;
};

std::string_view message_error_name(MessageErrorCode code) noexcept {
    switch (code) {
    case MessageErrorCode::UnbalancedBrace:
        return "unbalanced brace";
    case MessageErrorCode::ExpectedArgumentName:
        return "expected argument name";
    case MessageErrorCode::UnknownArgumentType:
        return "unknown argument type";
    case MessageErrorCode::ExpectedBranch:
        return "expected branch";
    case MessageErrorCode::MissingOtherBranch:
        return "missing other branch";
    case MessageErrorCode::DuplicateSelector:
        return "duplicate selector";
    case MessageErrorCode::InvalidSelector:
        return "invalid selector";
    case MessageErrorCode::InvalidOffset:
        return "invalid offset";
    case MessageErrorCode::TooDeep:
        return "too deep";
    case MessageErrorCode::TooLarge:
        return "too large";
    case MessageErrorCode::MissingArgument:
        return "missing argument";
    case MessageErrorCode::ArgumentTypeMismatch:
        return "argument type mismatch";
    }
    return "unknown";
}

ParsedMessage::ParsedMessage() : impl_(std::make_unique<Impl>()) {}
ParsedMessage::~ParsedMessage() = default;
ParsedMessage::ParsedMessage(ParsedMessage&&) noexcept = default;
ParsedMessage& ParsedMessage::operator=(ParsedMessage&&) noexcept = default;

std::expected<ParsedMessage, MessageError> ParsedMessage::parse(std::string_view pattern) {
    Parser parser(pattern);
    auto nodes = parser.run();
    if (!nodes) {
        return std::unexpected(std::move(nodes.error()));
    }
    ParsedMessage message;
    message.impl_->nodes = std::move(*nodes);
    return message;
}

std::expected<std::string, MessageError>
ParsedMessage::format(std::string_view locale, std::span<const MessageArgument> arguments) const {
    Formatter formatter{locale, arguments, {}, {}, false};
    if (!formatter.run(impl_->nodes, nullptr)) {
        return std::unexpected(std::move(formatter.error));
    }
    return std::move(formatter.out);
}

bool ParsedMessage::is_literal() const noexcept {
    for (const Node& node : impl_->nodes) {
        if (node.kind != NodeKind::Text) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::appfw
