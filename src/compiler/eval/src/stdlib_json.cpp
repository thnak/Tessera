// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): `JSON.parse`/`JSON.stringify`, `String(x)` and the text of JSON
// values. Parsing is strict RFC 8259, bounded in depth and value bytes, and charges budget steps
// for every value and token it reads. No locale or wall clock is involved.

#include "stdlib_internal.hpp"
#include "tessera/compiler/eval/number_text.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::eval::detail {
namespace {

constexpr std::size_t kMaxJsonDepth = 128;

class Parser {
public:
    Parser(std::string_view text, std::size_t max_bytes, std::size_t& steps)
        : text_(text),
          max_bytes_(max_bytes),
          steps_(steps) {}

    std::expected<Value, EvalError> parse() {
        skip_ws();
        auto value = parse_value(0);
        if (!value) {
            return value;
        }
        skip_ws();
        if (at_ != text_.size()) {
            return json_error("JSON text has trailing characters");
        }
        return value;
    }

private:
    std::unexpected<EvalError> json_error(std::string message) const {
        return fail("TESSERA_IR_EVAL_JSON", std::move(message));
    }

    std::unexpected<EvalError> budget_error() const {
        return fail("TESSERA_IR_EVAL_BUDGET",
                    "`jsonParse` would hold more bytes than the budget allows");
    }

    bool charge_bytes(std::size_t bytes) {
        bytes_ += bytes;
        return max_bytes_ == 0 || bytes_ <= max_bytes_;
    }

    void skip_ws() {
        while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\t' ||
                                      text_[at_] == '\n' || text_[at_] == '\r')) {
            ++at_;
        }
    }

    bool consume(std::string_view word) {
        if (text_.substr(at_, word.size()) != word) {
            return false;
        }
        at_ += word.size();
        return true;
    }

    std::expected<Value, EvalError> parse_value(std::size_t depth) {
        if (depth > kMaxJsonDepth) {
            return json_error("JSON value nests deeper than 128 levels");
        }
        if (at_ >= text_.size()) {
            return json_error("JSON text ends before a value");
        }
        ++steps_;
        if (!charge_bytes(16)) {
            return budget_error();
        }
        const char c = text_[at_];
        if (c == 'n') {
            if (!consume("null")) {
                return json_error("invalid JSON literal");
            }
            JsonValue json;
            json.kind = JsonValue::Kind::Null;
            return Value::of_json(std::move(json));
        }
        if (c == 't' || c == 'f') {
            const bool flag = c == 't';
            if (!consume(flag ? "true" : "false")) {
                return json_error("invalid JSON literal");
            }
            JsonValue json;
            json.kind = JsonValue::Kind::Bool;
            json.boolean = flag;
            return Value::of_json(std::move(json));
        }
        if (c == '"') {
            auto text = parse_string();
            if (!text) {
                return std::unexpected(std::move(text.error()));
            }
            JsonValue json;
            json.kind = JsonValue::Kind::String;
            json.text = std::move(*text);
            return Value::of_json(std::move(json));
        }
        if (c == '[') {
            return parse_array(depth);
        }
        if (c == '{') {
            return parse_object(depth);
        }
        return parse_number();
    }

    std::expected<std::string, EvalError> parse_string() {
        ++at_; // opening quote
        std::string out;
        while (at_ < text_.size()) {
            const auto c = static_cast<unsigned char>(text_[at_++]);
            if (c == '"') {
                if (!charge_bytes(out.size())) {
                    return budget_error();
                }
                return out;
            }
            if (c < 0x20U) {
                return json_error("unescaped control character in JSON string");
            }
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (at_ >= text_.size()) {
                return json_error("unterminated JSON escape");
            }
            const char esc = text_[at_++];
            switch (esc) {
            case '"':
                out.push_back('"');
                break;
            case '\\':
                out.push_back('\\');
                break;
            case '/':
                out.push_back('/');
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'n':
                out.push_back('\n');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'u': {
                std::uint32_t unit = 0;
                if (!read_hex4(unit)) {
                    return json_error("invalid JSON \\u escape");
                }
                if (unit >= 0xD800U && unit <= 0xDBFFU) {
                    if (at_ + 1 < text_.size() && text_[at_] == '\\' && text_[at_ + 1] == 'u') {
                        at_ += 2;
                        std::uint32_t low = 0;
                        if (!read_hex4(low) || low < 0xDC00U || low > 0xDFFFU) {
                            return json_error("invalid JSON surrogate pair");
                        }
                        unit = 0x10000U + ((unit - 0xD800U) << 10U) + (low - 0xDC00U);
                    } else {
                        return json_error("unpaired JSON high surrogate");
                    }
                } else if (unit >= 0xDC00U && unit <= 0xDFFFU) {
                    return json_error("unpaired JSON low surrogate");
                }
                out.append(utf8_encode(unit));
                break;
            }
            default:
                return json_error("invalid JSON escape");
            }
        }
        return json_error("unterminated JSON string");
    }

    bool read_hex4(std::uint32_t& out) {
        if (at_ + 4 > text_.size()) {
            return false;
        }
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[at_++];
            std::uint32_t digit = 0;
            if (c >= '0' && c <= '9') {
                digit = static_cast<std::uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                digit = static_cast<std::uint32_t>(10 + c - 'a');
            } else if (c >= 'A' && c <= 'F') {
                digit = static_cast<std::uint32_t>(10 + c - 'A');
            } else {
                return false;
            }
            value = (value << 4U) | digit;
        }
        out = value;
        return true;
    }

    std::expected<Value, EvalError> parse_number() {
        const std::size_t start = at_;
        if (at_ < text_.size() && text_[at_] == '-') {
            ++at_;
        }
        if (at_ >= text_.size() || text_[at_] < '0' || text_[at_] > '9') {
            return json_error("invalid JSON value");
        }
        if (text_[at_] == '0') {
            ++at_;
        } else {
            while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') {
                ++at_;
            }
        }
        if (at_ < text_.size() && text_[at_] == '.') {
            ++at_;
            const std::size_t frac = at_;
            while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') {
                ++at_;
            }
            if (at_ == frac) {
                return json_error("invalid JSON number fraction");
            }
        }
        if (at_ < text_.size() && (text_[at_] == 'e' || text_[at_] == 'E')) {
            ++at_;
            if (at_ < text_.size() && (text_[at_] == '+' || text_[at_] == '-')) {
                ++at_;
            }
            const std::size_t exp = at_;
            while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') {
                ++at_;
            }
            if (at_ == exp) {
                return json_error("invalid JSON number exponent");
            }
        }
        const std::string_view token = text_.substr(start, at_ - start);
        double value = 0.0;
        const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), value);
        if (ptr != token.data() + token.size() || ec == std::errc::invalid_argument) {
            return json_error("invalid JSON number");
        }
        if (ec == std::errc::result_out_of_range) {
            value = token.front() == '-' ? -std::numeric_limits<double>::infinity()
                                         : std::numeric_limits<double>::infinity();
            if (token.find('e') != std::string_view::npos ||
                token.find('E') != std::string_view::npos) {
                const std::size_t exp_at = token.find_first_of("eE");
                if (exp_at + 1 < token.size() && token[exp_at + 1] == '-') {
                    value = token.front() == '-' ? -0.0 : 0.0;
                }
            }
        }
        JsonValue json;
        json.kind = JsonValue::Kind::Number;
        json.number = value;
        return Value::of_json(std::move(json));
    }

    std::expected<Value, EvalError> parse_array(std::size_t depth) {
        ++at_;
        JsonValue json;
        json.kind = JsonValue::Kind::Array;
        skip_ws();
        if (at_ < text_.size() && text_[at_] == ']') {
            ++at_;
            return Value::of_json(std::move(json));
        }
        while (true) {
            skip_ws();
            auto item = parse_value(depth + 1);
            if (!item) {
                return std::unexpected(std::move(item.error()));
            }
            json.items.push_back(std::move(*item));
            skip_ws();
            if (at_ >= text_.size()) {
                return json_error("unterminated JSON array");
            }
            if (text_[at_] == ',') {
                ++at_;
                continue;
            }
            if (text_[at_] == ']') {
                ++at_;
                return Value::of_json(std::move(json));
            }
            return json_error("expected ',' or ']' in JSON array");
        }
    }

    std::expected<Value, EvalError> parse_object(std::size_t depth) {
        ++at_;
        JsonValue json;
        json.kind = JsonValue::Kind::Object;
        skip_ws();
        if (at_ < text_.size() && text_[at_] == '}') {
            ++at_;
            return Value::of_json(std::move(json));
        }
        while (true) {
            skip_ws();
            if (at_ >= text_.size() || text_[at_] != '"') {
                return json_error("JSON object key must be a string");
            }
            ++steps_;
            auto key = parse_string();
            if (!key) {
                return std::unexpected(std::move(key.error()));
            }
            skip_ws();
            if (at_ >= text_.size() || text_[at_] != ':') {
                return json_error("expected ':' after JSON object key");
            }
            ++at_;
            skip_ws();
            auto value = parse_value(depth + 1);
            if (!value) {
                return std::unexpected(std::move(value.error()));
            }
            bool replaced = false;
            for (auto& member : json.members) {
                if (member.first == *key) {
                    member.second = std::move(*value);
                    replaced = true;
                    break;
                }
            }
            if (!replaced) {
                if (!charge_bytes(key->size())) {
                    return budget_error();
                }
                json.members.emplace_back(std::move(*key), std::move(*value));
            }
            skip_ws();
            if (at_ >= text_.size()) {
                return json_error("unterminated JSON object");
            }
            if (text_[at_] == ',') {
                ++at_;
                continue;
            }
            if (text_[at_] == '}') {
                ++at_;
                return Value::of_json(std::move(json));
            }
            return json_error("expected ',' or '}' in JSON object");
        }
    }

    std::string_view text_;
    std::size_t at_ = 0;
    std::size_t max_bytes_ = 0;
    std::size_t& steps_;
    std::size_t bytes_ = 0;
};

} // namespace

std::expected<Value, EvalError> json_parse_text(std::string_view text, std::size_t max_bytes,
                                                std::size_t& steps) {
    Parser parser(text, max_bytes, steps);
    return parser.parse();
}

bool is_json_stdlib_function(std::string_view name) noexcept {
    return name == "jsonParse" || name == "jsonStringify";
}

std::expected<StdlibOutcome, EvalError>
call_json_stdlib(std::string_view name, std::span<const Value> args, std::size_t max_bytes) {
    if (name == "jsonParse") {
        if (args.size() != 1) {
            return arity(name, "one string");
        }
        const std::string* text = args[0].as_string();
        if (text == nullptr) {
            return type_error(name, "a string");
        }
        std::size_t steps = 0;
        auto parsed = json_parse_text(*text, max_bytes, steps);
        if (!parsed) {
            return std::unexpected(std::move(parsed.error()));
        }
        return StdlibOutcome{std::move(*parsed), steps};
    }
    if (name == "jsonStringify") {
        if (args.empty() || args.size() > 3) {
            return arity(name, "a value and an optional replacer and space");
        }
        std::string gap;
        if (args.size() == 2) {
            if (args[1].as_function() != nullptr) {
                gap.clear();
            } else {
                auto space = json_space_gap(args[1]);
                if (!space) {
                    return std::unexpected(std::move(space.error()));
                }
                gap = std::move(*space);
            }
        } else if (args.size() == 3) {
            if (!args[1].is_null() && args[1].as_function() == nullptr) {
                return type_error(name, "a null or function replacer");
            }
            auto space = json_space_gap(args[2]);
            if (!space) {
                return std::unexpected(std::move(space.error()));
            }
            gap = std::move(*space);
        }
        std::size_t steps = 0;
        auto text = json_stringify_value(args[0], 0, gap, max_bytes, steps);
        if (!text) {
            return std::unexpected(std::move(text.error()));
        }
        return StdlibOutcome{Value::of_string(std::move(*text)), steps};
    }
    return fail("TESSERA_IR_EVAL_FUNCTION",
                "`" + std::string(name) + "` is not a JSON standard-library function");
}

} // namespace tessera::compiler::eval::detail
