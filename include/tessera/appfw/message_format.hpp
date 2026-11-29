// SPDX-License-Identifier: MIT
//
// The ICU MessageFormat slice of the i18n module (docs/specs/i18n-v1.md section 2; issues #195 and
// #1046; design in docs/design/message-format.md).
//
// A pattern is parsed once into a small tree (`ParsedMessage::parse`, run by
// `MessageCatalog::create` so a malformed pattern is a build-time error, section 8.1) and formatted
// any number of times from that tree with no re-parsing. Formatting is a pure function of (pattern,
// locale language, arguments): no OS locale, no clock, no ICU data pack, so it is deterministic on
// every machine.
//
// Subset, stated because "ICU MessageFormat" is larger than this: simple arguments `{name}`,
// `{n, number[, style]}` and `{t, date|time[, style]}` (locale grouping, percent, currency and
// date/time styles from compiled CLDR subset tables, section 8 of the design note), `plural` with
// `=N` exact matches, `offset:N`, CLDR category keywords and `#`, `selectordinal`, `select`,
// nesting, and ICU's default apostrophe mode (`'{'` and `''`). Styles outside the tables (patterns,
// date skeletons, units) need the ICU data pack (docs/design/icu-data.md) and are rejected at parse
// time rather than shown verbatim.

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::appfw {

// A named argument value. Strings are borrowed for the duration of the call.
using MessageValue = std::variant<std::string_view, std::int64_t, double>;

struct MessageArgument {
    std::string_view name;
    MessageValue value;
};

enum class MessageErrorCode : std::uint8_t {
    UnbalancedBrace,
    ExpectedArgumentName,
    UnknownArgumentType,
    ExpectedBranch,
    MissingOtherBranch,
    DuplicateSelector,
    InvalidSelector,
    InvalidOffset,
    TooDeep,
    TooLarge,
    // Format time:
    MissingArgument,
    ArgumentTypeMismatch,
};

[[nodiscard]] std::string_view message_error_name(MessageErrorCode code) noexcept;

struct MessageError {
    MessageErrorCode code = MessageErrorCode::UnbalancedBrace;
    // Byte offset into the pattern for a parse error; zero for a format error.
    std::size_t offset = 0;
    // The argument involved, for the two format-time errors and selector errors.
    std::string argument;
};

class ParsedMessage {
public:
    static constexpr std::size_t kMaxPatternBytes = 8192;
    static constexpr std::size_t kMaxDepth = 16;
    static constexpr std::size_t kMaxNodes = 1024;

    // Parses and validates `pattern`: balanced braces, known argument types, an `other` branch on
    // every plural/select, no duplicate selectors, bounded depth and size.
    [[nodiscard]] static std::expected<ParsedMessage, MessageError> parse(std::string_view pattern);

    ParsedMessage();
    ~ParsedMessage();
    ParsedMessage(ParsedMessage&&) noexcept;
    ParsedMessage& operator=(ParsedMessage&&) noexcept;
    ParsedMessage(const ParsedMessage&) = delete;
    ParsedMessage& operator=(const ParsedMessage&) = delete;

    // Formats with `locale` (a normalized tag; only its language selects plural rules). A missing
    // argument or a plural over a non-number is an error value, never an exception; the caller
    // decides what to show (the catalog shows the visible id, section 8.1).
    [[nodiscard]] std::expected<std::string, MessageError>
    format(std::string_view locale, std::span<const MessageArgument> arguments) const;

    // True when the pattern has no argument at all: it is a plain string and `format` ignores its
    // inputs.
    [[nodiscard]] bool is_literal() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::appfw
