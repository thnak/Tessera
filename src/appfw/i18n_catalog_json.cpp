// SPDX-License-Identifier: MIT

#include "tessera/appfw/i18n_catalog_json.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace tessera::appfw {
namespace {

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

class Reader {
public:
    explicit Reader(std::string_view text)
        : text_(text) {
        if (text_.substr(0, 3) == "\xEF\xBB\xBF") {
            at_ = 3;
        }
    }

    [[nodiscard]] CatalogJsonError error(std::string message) const {
        return {std::move(message), at_};
    }

    void skip() {
        while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\t' ||
                                      text_[at_] == '\n' || text_[at_] == '\r')) {
            ++at_;
        }
    }

    bool eat(char c) {
        skip();
        if (at_ < text_.size() && text_[at_] == c) {
            ++at_;
            return true;
        }
        return false;
    }

    [[nodiscard]] bool at_end() {
        skip();
        return at_ >= text_.size();
    }

    std::expected<std::string, CatalogJsonError> string() {
        if (!eat('"')) {
            return std::unexpected(error("expected a string"));
        }
        std::string out;
        while (true) {
            if (at_ >= text_.size()) {
                return std::unexpected(error("unterminated string"));
            }
            const char c = text_[at_];
            if (c == '"') {
                ++at_;
                return out;
            }
            if (static_cast<unsigned char>(c) < 0x20) {
                return std::unexpected(error("raw control character in a string"));
            }
            ++at_;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at_ >= text_.size()) {
                return std::unexpected(error("unterminated string"));
            }
            const char escape = text_[at_++];
            switch (escape) {
            case '"':
            case '\\':
            case '/':
                out += escape;
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case 'u': {
                auto first = hex4();
                if (!first) {
                    return std::unexpected(first.error());
                }
                std::uint32_t cp = *first;
                if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    return std::unexpected(error("unpaired low surrogate"));
                }
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (text_.substr(at_, 2) != "\\u") {
                        return std::unexpected(error("unpaired high surrogate"));
                    }
                    at_ += 2;
                    auto second = hex4();
                    if (!second) {
                        return std::unexpected(second.error());
                    }
                    if (*second < 0xDC00 || *second > 0xDFFF) {
                        return std::unexpected(error("unpaired high surrogate"));
                    }
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (*second - 0xDC00);
                }
                append_utf8(out, cp);
                break;
            }
            default:
                return std::unexpected(error("unknown escape"));
            }
        }
    }

private:
    std::expected<std::uint32_t, CatalogJsonError> hex4() {
        if (at_ + 4 > text_.size()) {
            return std::unexpected(error("short \\u escape"));
        }
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            const char c = text_[at_ + i];
            std::uint32_t digit = 0;
            if (c >= '0' && c <= '9') {
                digit = static_cast<std::uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                digit = static_cast<std::uint32_t>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                digit = static_cast<std::uint32_t>(c - 'A' + 10);
            } else {
                return std::unexpected(error("bad hex digit in a \\u escape"));
            }
            value = value * 16 + digit;
        }
        at_ += 4;
        return value;
    }

    std::string_view text_;
    std::size_t at_ = 0;
};

} // namespace

std::expected<void, CatalogJsonError> LoadedMessages::add_json(std::string_view locale,
                                                               std::string_view json) {
    Reader reader(json);
    if (!reader.eat('{')) {
        return std::unexpected(reader.error("a catalog is one JSON object"));
    }
    const std::size_t strings_before = strings_.size();
    const std::size_t entries_before = entries_.size();
    const auto rollback = [&](CatalogJsonError error) -> std::unexpected<CatalogJsonError> {
        entries_.resize(entries_before);
        while (strings_.size() > strings_before) {
            strings_.pop_back();
        }
        return std::unexpected(std::move(error));
    };

    const std::string& tag = strings_.emplace_back(locale);
    if (!reader.eat('}')) {
        do {
            auto key = reader.string();
            if (!key) {
                return rollback(key.error());
            }
            if (!reader.eat(':')) {
                return rollback(reader.error("expected ':' after \"" + *key + "\""));
            }
            auto value = reader.string();
            if (!value) {
                return rollback(value.error().message == "expected a string"
                                    ? reader.error("the value of \"" + *key +
                                                   "\" must be a string (catalogs are flat)")
                                    : value.error());
            }
            const bool duplicate = std::any_of(
                entries_.begin() + static_cast<std::ptrdiff_t>(entries_before), entries_.end(),
                [&](const MessageEntry& entry) { return entry.id == *key; });
            if (duplicate) {
                return rollback(reader.error("duplicate key \"" + *key + "\""));
            }
            const std::string& id = strings_.emplace_back(std::move(*key));
            const std::string& pattern = strings_.emplace_back(std::move(*value));
            entries_.push_back({id, tag, {pattern}});
        } while (reader.eat(','));
        if (!reader.eat('}')) {
            return rollback(reader.error("expected '}' or ','"));
        }
    }
    if (!reader.at_end()) {
        return rollback(reader.error("text after the catalog object"));
    }
    if (std::find(locales_.begin(), locales_.end(), locale) == locales_.end()) {
        locales_.emplace_back(locale);
    }
    return {};
}

} // namespace tessera::appfw
