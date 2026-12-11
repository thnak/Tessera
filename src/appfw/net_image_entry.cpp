// SPDX-License-Identifier: MIT

#include "tessera/appfw/net_image_entry.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string>
#include <system_error>

namespace tessera::appfw {
namespace {

constexpr std::string_view kMagic = "TIMG1\n";

void put_field(std::string& out, std::string_view value) {
    out += std::to_string(value.size());
    out += '\n';
    out += value;
}

// Reads one `<length>\n<bytes>` field at `cursor`; false when it does not parse or overruns.
bool take_field(std::string_view bytes, std::size_t& cursor, std::string& out) {
    const std::size_t newline = bytes.find('\n', cursor);
    if (newline == std::string_view::npos || newline == cursor || newline - cursor > 8) {
        return false;
    }
    std::size_t length = 0;
    const char* first = bytes.data() + cursor;
    const char* last = bytes.data() + newline;
    const auto parsed = std::from_chars(first, last, length);
    if (parsed.ec != std::errc{} || parsed.ptr != last) {
        return false;
    }
    cursor = newline + 1;
    if (length > bytes.size() - cursor) {
        return false;
    }
    out.assign(bytes.substr(cursor, length));
    cursor += length;
    return true;
}

char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

} // namespace

std::string encode_net_image_entry(const NetImageEntry& entry) {
    std::string out;
    out.reserve(kMagic.size() + entry.url.size() + entry.etag.size() + entry.last_modified.size() +
                entry.body.size() + 32);
    out += kMagic;
    put_field(out, entry.url);
    put_field(out, entry.etag);
    put_field(out, entry.last_modified);
    out += entry.body;
    return out;
}

std::optional<NetImageEntry> decode_net_image_entry(std::string_view bytes) {
    if (!bytes.starts_with(kMagic)) {
        return std::nullopt;
    }
    NetImageEntry entry;
    std::size_t cursor = kMagic.size();
    if (!take_field(bytes, cursor, entry.url) || !take_field(bytes, cursor, entry.etag) ||
        !take_field(bytes, cursor, entry.last_modified) || entry.url.empty() ||
        cursor >= bytes.size()) {
        return std::nullopt;
    }
    entry.body.assign(bytes.substr(cursor));
    return entry;
}

std::string net_image_cache_name(std::string_view url) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const char c : url) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1099511628211ULL;
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string name = "img-";
    for (int shift = 60; shift >= 0; shift -= 4) {
        name += kHex[(hash >> shift) & 0xF];
    }
    return name;
}

bool cache_control_no_store(const NetHeaders& headers) {
    constexpr std::string_view kDirective = "no-store";
    for (const auto& [name, value] : headers) {
        if (!header_name_equals(name, "Cache-Control")) {
            continue;
        }
        std::size_t begin = 0;
        while (begin <= value.size()) {
            const std::size_t comma = value.find(',', begin);
            const std::size_t end = comma == std::string::npos ? value.size() : comma;
            std::string_view token(value.data() + begin, end - begin);
            while (!token.empty() && (token.front() == ' ' || token.front() == '\t')) {
                token.remove_prefix(1);
            }
            while (!token.empty() && (token.back() == ' ' || token.back() == '\t')) {
                token.remove_suffix(1);
            }
            if (token.size() == kDirective.size()) {
                bool same = true;
                for (std::size_t index = 0; index < token.size(); ++index) {
                    same = same && lower(token[index]) == kDirective[index];
                }
                if (same) {
                    return true;
                }
            }
            if (comma == std::string::npos) {
                break;
            }
            begin = comma + 1;
        }
    }
    return false;
}

} // namespace tessera::appfw
