// SPDX-License-Identifier: MIT
//
// ICU MessageFormat subset for the message catalog (docs/specs/i18n-v1.md sections 2 and 8.1;
// issue #195, follow-up of the verbatim-pattern catalog slice).
//
// Supported: `{name}` substitution, `{name, plural, =N {..} one {..} other {..}}` with `offset:`
// and
// `#`, `selectordinal`, `{name, select, a {..} other {..}}`, nesting (bounded), and ICU apostrophe
// quoting (`''` is an apostrophe, `'{'` quotes a brace). Anything else (`number`, `date` and other
// skeleton types) is a parse error rather than a silent literal, so a catalog build can fail on it.
//
// What is deliberately not here: the plural *rules*. Which category a number falls in is locale
// data (CLDR), and inventing a second plural engine is what the spec rejects. `PluralRules` is the
// seam: the ICU-backed implementation plugs in when the data pack is on, tests use a fake, and a
// null rules pointer degrades to exact matches then `other` ("Missing plural category -> other
// fallback; no crash", i18n-v1.md section 8.1). Numbers are rendered locale-neutrally (ASCII
// digits, shortest round-trip); locale digit shaping belongs to the number formatter.
//
// No threads, no I/O, no clock. Parsing allocates; compile once, format many.

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace tessera::appfw {

class MessageCatalog;

enum class PluralCategory : std::uint8_t { Zero, One, Two, Few, Many, Other };

// Locale data seam. Implementations must be pure functions of their arguments.
class PluralRules {
public:
    virtual ~PluralRules() = default;
    [[nodiscard]] virtual PluralCategory select(std::string_view locale, double value,
                                                bool ordinal) const = 0;
};

struct MessageArg {
    std::string_view name;
    std::variant<std::int64_t, double, std::string_view> value;
};

enum class MessageFormatErrorCode : std::uint8_t {
    UnbalancedBrace,
    EmptyArgumentName,
    UnsupportedArgumentType,
    MissingOtherCase,
    MalformedCase,
    DuplicateCase,
    MalformedOffset,
    NestingTooDeep,
    MissingArgument,
    ArgumentTypeMismatch,
};

struct MessageFormatError {
    MessageFormatErrorCode code{};
    std::size_t position = 0; // byte offset in the pattern (parse errors); 0 for format errors
    std::string subject;      // the argument name, when there is one
};

class CompiledMessage {
public:
    static constexpr std::size_t kMaxDepth = 8;

    [[nodiscard]] static std::expected<CompiledMessage, MessageFormatError>
    compile(std::string_view pattern);

    // Formats against `locale` (a resolved tag) and named arguments. A missing argument or a type
    // mismatch is an error value, never a crash and never a throw.
    [[nodiscard]] std::expected<std::string, MessageFormatError>
    format(std::string_view locale, std::span<const MessageArg> args,
           const PluralRules* rules = nullptr) const;

    // True when the pattern has no arguments (the catalog fast path: serve the text as is).
    [[nodiscard]] bool is_literal() const noexcept {
        return root_.size() <= 1 && (root_.empty() || root_.front().kind == Kind::Literal);
    }

private:
    friend struct MessageParser;

    enum class Kind : std::uint8_t { Literal, Argument, Pound, Plural, Select };
    struct Case;

    struct Node {
        Kind kind = Kind::Literal;
        std::string text; // literal text or argument name
        bool ordinal = false;
        double offset = 0.0;
        std::vector<Case> cases;
    };

    struct Case {
        std::string key; // plural category / select key; empty when `exact`
        bool exact = false;
        double exact_value = 0.0;
        std::vector<Node> body;
    };

    std::vector<Node> root_;
};

// Looks `id` up through the catalog's fallback chain, then compiles and formats it. A pattern that
// does not parse or format falls back to the visible id, the same contract as a missing key.
[[nodiscard]] std::string format_message(const MessageCatalog& catalog, std::string_view id,
                                         std::string_view resolved_locale,
                                         std::span<const MessageArg> args,
                                         const PluralRules* rules = nullptr);

} // namespace tessera::appfw
