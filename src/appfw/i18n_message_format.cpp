// SPDX-License-Identifier: MIT
//
// ICU MessageFormat subset: a recursive-descent compiler and a tree-walking formatter. See the
// header for the supported grammar and what is deliberately left to PluralRules.

#include "tessera/appfw/i18n_catalog.hpp"
#include "tessera/appfw/i18n_message_format.hpp"

#include <charconv>
#include <cmath>
#include <system_error>
#include <utility>

namespace tessera::appfw {

struct MessageParser {
    using Node = CompiledMessage::Node;
    using Case = CompiledMessage::Case;
    using Kind = CompiledMessage::Kind;

    std::string_view src;
    std::size_t pos = 0;
    MessageFormatError error{};
    bool failed = false;

    bool fail(MessageFormatErrorCode code, std::string subject = {}) {
        if (!failed) {
            failed = true;
            error = MessageFormatError{code, pos, std::move(subject)};
        }
        return false;
    }

    void skip_space() {
        while (pos < src.size() &&
               (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\n' || src[pos] == '\r')) {
            ++pos;
        }
    }

    static bool is_space(char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    }

    // Parses a run of literals and arguments. Stops before a closing brace when `nested`.
    bool sequence(std::vector<Node>& out, std::size_t depth, bool nested, bool in_plural) {
        std::string literal;
        const auto flush = [&] {
            if (!literal.empty()) {
                Node node;
                node.text = std::move(literal);
                out.push_back(std::move(node));
                literal.clear();
            }
        };
        while (pos < src.size()) {
            const char c = src[pos];
            if (c == '}') {
                if (!nested) {
                    return fail(MessageFormatErrorCode::UnbalancedBrace);
                }
                break;
            }
            if (c == '{') {
                flush();
                if (!argument(out, depth + 1, in_plural)) {
                    return false;
                }
                continue;
            }
            if (c == '#' && in_plural) {
                flush();
                Node node;
                node.kind = Kind::Pound;
                out.push_back(std::move(node));
                ++pos;
                continue;
            }
            if (c == '\'') {
                const char next = pos + 1 < src.size() ? src[pos + 1] : '\0';
                if (next == '\'') {
                    literal.push_back('\'');
                    pos += 2;
                    continue;
                }
                if (next == '{' || next == '}' || (next == '#' && in_plural)) {
                    ++pos;
                    while (pos < src.size()) {
                        if (src[pos] == '\'') {
                            if (pos + 1 < src.size() && src[pos + 1] == '\'') {
                                literal.push_back('\'');
                                pos += 2;
                                continue;
                            }
                            ++pos;
                            break;
                        }
                        literal.push_back(src[pos++]);
                    }
                    continue;
                }
            }
            literal.push_back(c);
            ++pos;
        }
        flush();
        return true;
    }

    std::string word() {
        const std::size_t start = pos;
        while (pos < src.size() && !is_space(src[pos]) && src[pos] != ',' && src[pos] != '}' &&
               src[pos] != '{') {
            ++pos;
        }
        return std::string(src.substr(start, pos - start));
    }

    static bool parse_number(std::string_view text, double& value) {
        if (text.empty()) {
            return false;
        }
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        return result.ec == std::errc{} && result.ptr == text.data() + text.size();
    }

    bool argument(std::vector<Node>& out, std::size_t depth, bool in_plural) {
        if (depth > CompiledMessage::kMaxDepth) {
            return fail(MessageFormatErrorCode::NestingTooDeep);
        }
        ++pos; // '{'
        skip_space();
        Node node;
        node.text = word();
        if (node.text.empty()) {
            return fail(MessageFormatErrorCode::EmptyArgumentName);
        }
        skip_space();
        if (pos >= src.size()) {
            return fail(MessageFormatErrorCode::UnbalancedBrace);
        }
        if (src[pos] == '}') {
            ++pos;
            node.kind = Kind::Argument;
            out.push_back(std::move(node));
            return true;
        }
        if (src[pos] != ',') {
            return fail(MessageFormatErrorCode::UnbalancedBrace);
        }
        ++pos;
        skip_space();
        const std::string type = word();
        const bool plural = type == "plural";
        const bool ordinal = type == "selectordinal";
        if (!plural && !ordinal && type != "select") {
            return fail(MessageFormatErrorCode::UnsupportedArgumentType, type);
        }
        skip_space();
        if (pos >= src.size() || src[pos] != ',') {
            return fail(MessageFormatErrorCode::MalformedCase, node.text);
        }
        ++pos;
        skip_space();
        node.kind = (plural || ordinal) ? Kind::Plural : Kind::Select;
        node.ordinal = ordinal;
        if (node.kind == Kind::Plural && src.substr(pos, 7) == "offset:") {
            pos += 7;
            skip_space();
            if (!parse_number(word(), node.offset)) {
                return fail(MessageFormatErrorCode::MalformedOffset, node.text);
            }
            skip_space();
        }
        const bool plural_body = node.kind == Kind::Plural;
        bool has_other = false;
        while (true) {
            skip_space();
            if (pos >= src.size()) {
                return fail(MessageFormatErrorCode::UnbalancedBrace);
            }
            if (src[pos] == '}') {
                ++pos;
                break;
            }
            Case entry;
            const std::string key = word();
            if (key.empty()) {
                return fail(MessageFormatErrorCode::MalformedCase, node.text);
            }
            if (plural_body && key.front() == '=') {
                entry.exact = true;
                if (!parse_number(std::string_view(key).substr(1), entry.exact_value)) {
                    return fail(MessageFormatErrorCode::MalformedCase, key);
                }
            } else {
                if (plural_body && key != "zero" && key != "one" && key != "two" && key != "few" &&
                    key != "many" && key != "other") {
                    return fail(MessageFormatErrorCode::MalformedCase, key);
                }
                entry.key = key;
                has_other = has_other || key == "other";
            }
            for (const Case& existing : node.cases) {
                if (existing.exact == entry.exact && existing.key == entry.key &&
                    existing.exact_value == entry.exact_value) {
                    return fail(MessageFormatErrorCode::DuplicateCase, key);
                }
            }
            skip_space();
            if (pos >= src.size() || src[pos] != '{') {
                return fail(MessageFormatErrorCode::MalformedCase, key);
            }
            ++pos;
            if (!sequence(entry.body, depth, true, plural_body || in_plural)) {
                return false;
            }
            if (pos >= src.size()) {
                return fail(MessageFormatErrorCode::UnbalancedBrace);
            }
            ++pos; // '}' of the case
            node.cases.push_back(std::move(entry));
        }
        if (!has_other) {
            return fail(MessageFormatErrorCode::MissingOtherCase, node.text);
        }
        out.push_back(std::move(node));
        return true;
    }
};

namespace {

const char* category_name(PluralCategory category) {
    switch (category) {
    case PluralCategory::Zero:
        return "zero";
    case PluralCategory::One:
        return "one";
    case PluralCategory::Two:
        return "two";
    case PluralCategory::Few:
        return "few";
    case PluralCategory::Many:
        return "many";
    case PluralCategory::Other:
        return "other";
    }
    return "other";
}

void append_number(std::string& out, double value) {
    char buffer[40];
    std::to_chars_result result{};
    if (std::floor(value) == value && std::fabs(value) < 9.0e15) {
        result = std::to_chars(buffer, buffer + sizeof(buffer), static_cast<std::int64_t>(value));
    } else {
        result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    }
    out.append(buffer, result.ptr);
}

const MessageArg* find_arg(std::span<const MessageArg> args, std::string_view name) {
    for (const MessageArg& arg : args) {
        if (arg.name == name) {
            return &arg;
        }
    }
    return nullptr;
}

} // namespace

std::expected<CompiledMessage, MessageFormatError>
CompiledMessage::compile(std::string_view pattern) {
    MessageParser parser;
    parser.src = pattern;
    CompiledMessage message;
    if (!parser.sequence(message.root_, 0, false, false)) {
        return std::unexpected(parser.error);
    }
    return message;
}

std::expected<std::string, MessageFormatError>
CompiledMessage::format(std::string_view locale, std::span<const MessageArg> args,
                        const PluralRules* rules) const {
    struct Walk {
        std::string_view locale;
        std::span<const MessageArg> args;
        const PluralRules* rules;
        std::string out;
        MessageFormatError error{};
        bool failed = false;

        bool fail(MessageFormatErrorCode code, std::string_view subject) {
            error = MessageFormatError{code, 0, std::string(subject)};
            failed = true;
            return false;
        }

        bool run(const std::vector<CompiledMessage::Node>& nodes, double pound) {
            for (const CompiledMessage::Node& node : nodes) {
                switch (node.kind) {
                case CompiledMessage::Kind::Literal:
                    out += node.text;
                    break;
                case CompiledMessage::Kind::Pound:
                    append_number(out, pound);
                    break;
                case CompiledMessage::Kind::Argument: {
                    const MessageArg* arg = find_arg(args, node.text);
                    if (arg == nullptr) {
                        return fail(MessageFormatErrorCode::MissingArgument, node.text);
                    }
                    if (const auto* text = std::get_if<std::string_view>(&arg->value)) {
                        out += *text;
                    } else if (const auto* whole = std::get_if<std::int64_t>(&arg->value)) {
                        append_number(out, static_cast<double>(*whole));
                    } else {
                        append_number(out, std::get<double>(arg->value));
                    }
                    break;
                }
                case CompiledMessage::Kind::Select: {
                    const MessageArg* arg = find_arg(args, node.text);
                    if (arg == nullptr) {
                        return fail(MessageFormatErrorCode::MissingArgument, node.text);
                    }
                    const auto* key = std::get_if<std::string_view>(&arg->value);
                    if (key == nullptr) {
                        return fail(MessageFormatErrorCode::ArgumentTypeMismatch, node.text);
                    }
                    const Case* chosen = nullptr;
                    for (const Case& entry : node.cases) {
                        if (entry.key == *key) {
                            chosen = &entry;
                            break;
                        }
                        if (entry.key == "other") {
                            chosen = &entry;
                        }
                    }
                    if (!run(chosen->body, pound)) {
                        return false;
                    }
                    break;
                }
                case CompiledMessage::Kind::Plural: {
                    const MessageArg* arg = find_arg(args, node.text);
                    if (arg == nullptr) {
                        return fail(MessageFormatErrorCode::MissingArgument, node.text);
                    }
                    double value = 0.0;
                    if (const auto* whole = std::get_if<std::int64_t>(&arg->value)) {
                        value = static_cast<double>(*whole);
                    } else if (const auto* real = std::get_if<double>(&arg->value)) {
                        value = *real;
                    } else {
                        return fail(MessageFormatErrorCode::ArgumentTypeMismatch, node.text);
                    }
                    const double adjusted = value - node.offset;
                    const Case* chosen = nullptr;
                    for (const Case& entry : node.cases) {
                        if (entry.exact && entry.exact_value == value) {
                            chosen = &entry;
                            break;
                        }
                    }
                    if (chosen == nullptr && rules != nullptr) {
                        const std::string_view name =
                            category_name(rules->select(locale, adjusted, node.ordinal));
                        for (const Case& entry : node.cases) {
                            if (!entry.exact && entry.key == name) {
                                chosen = &entry;
                                break;
                            }
                        }
                    }
                    if (chosen == nullptr) {
                        for (const Case& entry : node.cases) {
                            if (!entry.exact && entry.key == "other") {
                                chosen = &entry;
                                break;
                            }
                        }
                    }
                    if (!run(chosen->body, adjusted)) {
                        return false;
                    }
                    break;
                }
                }
            }
            return true;
        }
    };
    Walk walk{locale, args, rules, {}, {}, false};
    if (!walk.run(root_, 0.0)) {
        return std::unexpected(walk.error);
    }
    return std::move(walk.out);
}

std::string format_message(const MessageCatalog& catalog, std::string_view id,
                           std::string_view resolved_locale, std::span<const MessageArg> args,
                           const PluralRules* rules) {
    const std::string_view pattern = catalog.text(id, resolved_locale);
    if (pattern == id) {
        return std::string(id);
    }
    auto compiled = CompiledMessage::compile(pattern);
    if (!compiled.has_value()) {
        return std::string(id);
    }
    if (compiled->is_literal()) {
        return std::string(pattern);
    }
    auto formatted = compiled->format(resolved_locale, args, rules);
    return formatted.has_value() ? std::move(*formatted) : std::string(id);
}

} // namespace tessera::appfw
