// SPDX-License-Identifier: MIT

#include "catalog.hpp"

#include <cctype>

namespace notes {
namespace {

struct Reader {
    std::string_view text;
    std::size_t at = 0;

    void skip() {
        while (at < text.size() && std::isspace(static_cast<unsigned char>(text[at])) != 0) {
            ++at;
        }
    }
    bool eat(char c) {
        skip();
        if (at < text.size() && text[at] == c) {
            ++at;
            return true;
        }
        return false;
    }
    // A JSON string; \uXXXX is decoded to UTF-8 (BMP only, which the catalogs use).
    std::expected<std::string, std::string> string() {
        if (!eat('"')) {
            return std::unexpected("expected a string at offset " + std::to_string(at));
        }
        std::string out;
        while (at < text.size() && text[at] != '"') {
            char c = text[at++];
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at >= text.size()) {
                break;
            }
            c = text[at++];
            switch (c) {
            case 'n':
                out += '\n';
                break;
            case 't':
                out += '\t';
                break;
            case 'u': {
                if (at + 4 > text.size()) {
                    return std::unexpected("short \\u escape");
                }
                const unsigned cp =
                    static_cast<unsigned>(std::stoul(std::string(text.substr(at, 4)), nullptr, 16));
                at += 4;
                if (cp < 0x80) {
                    out += static_cast<char>(cp);
                } else if (cp < 0x800) {
                    out += static_cast<char>(0xC0 | (cp >> 6));
                    out += static_cast<char>(0x80 | (cp & 0x3F));
                } else {
                    out += static_cast<char>(0xE0 | (cp >> 12));
                    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                    out += static_cast<char>(0x80 | (cp & 0x3F));
                }
                break;
            }
            default:
                out += c;
            }
        }
        if (at >= text.size()) {
            return std::unexpected("unterminated string");
        }
        ++at;
        return out;
    }
};

} // namespace

std::expected<void, std::string> add_catalog(LoadedCatalog& into, std::string_view locale,
                                             std::string_view json) {
    Reader reader{json};
    if (!reader.eat('{')) {
        return std::unexpected("a catalog is one JSON object");
    }
    const std::string& tag = into.strings.emplace_back(locale);
    if (reader.eat('}')) {
        return {};
    }
    do {
        auto key = reader.string();
        if (!key) {
            return std::unexpected(key.error());
        }
        if (!reader.eat(':')) {
            return std::unexpected("expected ':' after \"" + *key + "\"");
        }
        auto value = reader.string();
        if (!value) {
            return std::unexpected(value.error());
        }
        const std::string& id = into.strings.emplace_back(std::move(*key));
        const std::string& pattern = into.strings.emplace_back(std::move(*value));
        into.entries.push_back({id, tag, {pattern}});
    } while (reader.eat(','));
    if (!reader.eat('}')) {
        return std::unexpected("expected '}' or ','");
    }
    return {};
}

} // namespace notes
