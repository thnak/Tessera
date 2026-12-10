// SPDX-License-Identifier: MIT

#include "tessera/appfw/websocket_handshake.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstring>

namespace tessera::appfw {
namespace {

constexpr std::string_view kGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

std::uint32_t rotl(std::uint32_t value, int bits) noexcept {
    return (value << bits) | (value >> (32 - bits));
}

// SHA-1 (FIPS 180-4). Used only for the handshake accept value, which is not a security boundary.
std::array<std::uint8_t, 20> sha1(std::string_view data) {
    std::uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    std::string message(data);
    message.push_back(static_cast<char>(0x80));
    while (message.size() % 64 != 56) {
        message.push_back('\0');
    }
    const std::uint64_t bits = static_cast<std::uint64_t>(data.size()) * 8u;
    for (int shift = 56; shift >= 0; shift -= 8) {
        message.push_back(static_cast<char>((bits >> shift) & 0xFFu));
    }
    for (std::size_t offset = 0; offset < message.size(); offset += 64) {
        std::uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            const auto* p = reinterpret_cast<const unsigned char*>(message.data() + offset + i * 4);
            w[i] = (std::uint32_t{p[0]} << 24) | (std::uint32_t{p[1]} << 16) |
                   (std::uint32_t{p[2]} << 8) | std::uint32_t{p[3]};
        }
        for (int i = 16; i < 80; ++i) {
            w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f = 0;
            std::uint32_t k = 0;
            if (i < 20) {
                f = (b & c) | (~b & d);
                k = 0x5A827999u;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1u;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDCu;
            } else {
                f = b ^ c ^ d;
                k = 0xCA62C1D6u;
            }
            const std::uint32_t next = rotl(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rotl(b, 30);
            b = a;
            a = next;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
    }
    std::array<std::uint8_t, 20> out{};
    for (int i = 0; i < 5; ++i) {
        for (int j = 0; j < 4; ++j) {
            out[static_cast<std::size_t>(i * 4 + j)] =
                static_cast<std::uint8_t>(h[i] >> (24 - 8 * j));
        }
    }
    return out;
}

std::string base64(const std::uint8_t* data, std::size_t size) {
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((size + 2) / 3 * 4);
    for (std::size_t i = 0; i < size; i += 3) {
        const std::uint32_t chunk = (std::uint32_t{data[i]} << 16) |
                                    (i + 1 < size ? std::uint32_t{data[i + 1]} << 8 : 0u) |
                                    (i + 2 < size ? std::uint32_t{data[i + 2]} : 0u);
        out.push_back(kAlphabet[(chunk >> 18) & 63u]);
        out.push_back(kAlphabet[(chunk >> 12) & 63u]);
        out.push_back(i + 1 < size ? kAlphabet[(chunk >> 6) & 63u] : '=');
        out.push_back(i + 2 < size ? kAlphabet[chunk & 63u] : '=');
    }
    return out;
}

std::string lower(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

// True when the comma-separated `list` has `token` (case-insensitive).
bool has_token(std::string_view list, std::string_view token) {
    while (!list.empty()) {
        const std::size_t comma = list.find(',');
        if (lower(trim(list.substr(0, comma))) == token) {
            return true;
        }
        if (comma == std::string_view::npos) {
            break;
        }
        list.remove_prefix(comma + 1);
    }
    return false;
}

bool owned_by_handshake(std::string_view name) {
    const std::string folded = lower(name);
    return folded == "host" || folded == "upgrade" || folded == "connection" ||
           folded.starts_with("sec-websocket-");
}

} // namespace

std::expected<WebSocketUrl, std::string> parse_websocket_url(std::string_view url) {
    const std::size_t scheme_end = url.find("://");
    if (scheme_end == std::string_view::npos) {
        return std::unexpected("the URL has no scheme");
    }
    const std::string scheme = lower(url.substr(0, scheme_end));
    WebSocketUrl out;
    if (scheme == "ws" || scheme == "http") {
        out.secure = false;
    } else if (scheme == "wss" || scheme == "https") {
        out.secure = true;
    } else {
        return std::unexpected("the scheme must be ws, wss, http or https");
    }
    out.port = out.secure ? 443 : 80;
    std::string_view rest = url.substr(scheme_end + 3);
    if (rest.find('#') != std::string_view::npos) {
        return std::unexpected("a WebSocket URL has no fragment");
    }
    const std::size_t path_start = rest.find_first_of("/?");
    std::string_view authority = rest.substr(0, path_start);
    out.target = path_start == std::string_view::npos ? "/" : std::string(rest.substr(path_start));
    if (out.target.front() == '?') {
        out.target.insert(out.target.begin(), '/');
    }
    if (authority.find('@') != std::string_view::npos) {
        return std::unexpected("user info in a WebSocket URL is not accepted; send a header");
    }
    std::string_view port_text;
    if (!authority.empty() && authority.front() == '[') {
        const std::size_t close = authority.find(']');
        if (close == std::string_view::npos) {
            return std::unexpected("an IPv6 host is missing its closing bracket");
        }
        out.host = std::string(authority.substr(1, close - 1));
        std::string_view tail = authority.substr(close + 1);
        if (!tail.empty()) {
            if (tail.front() != ':') {
                return std::unexpected("text after the IPv6 host");
            }
            port_text = tail.substr(1);
        }
    } else {
        const std::size_t colon = authority.rfind(':');
        out.host = std::string(authority.substr(0, colon));
        if (colon != std::string_view::npos) {
            port_text = authority.substr(colon + 1);
        }
    }
    if (out.host.empty()) {
        return std::unexpected("the URL has no host");
    }
    if (authority.find(':') != std::string_view::npos && port_text.empty() &&
        authority.back() == ':') {
        return std::unexpected("the port is empty");
    }
    bool explicit_port = false;
    if (!port_text.empty()) {
        unsigned value = 0;
        const auto [end, error] =
            std::from_chars(port_text.data(), port_text.data() + port_text.size(), value);
        if (error != std::errc{} || end != port_text.data() + port_text.size() || value == 0 ||
            value > 65535) {
            return std::unexpected("the port must be 1 to 65535");
        }
        explicit_port = value != (out.secure ? 443u : 80u);
        out.port = static_cast<std::uint16_t>(value);
    }
    const bool ipv6 = out.host.find(':') != std::string::npos;
    out.host_header = ipv6 ? "[" + out.host + "]" : out.host;
    if (explicit_port) {
        out.host_header += ":" + std::to_string(out.port);
    }
    return out;
}

std::string websocket_key(const std::array<std::uint8_t, 16>& nonce) {
    return base64(nonce.data(), nonce.size());
}

std::string websocket_accept_for(std::string_view key) {
    std::string joined(key);
    joined += kGuid;
    const auto digest = sha1(joined);
    return base64(digest.data(), digest.size());
}

std::expected<std::string, std::string>
websocket_upgrade_request(const WebSocketUrl& url, std::string_view key, const NetHeaders& extra) {
    if (url.host_header.empty() || url.target.empty() || url.target.front() != '/') {
        return std::unexpected("the URL was not parsed by parse_websocket_url");
    }
    if (!valid_header_value(url.target) || url.target.find(' ') != std::string::npos ||
        !valid_header_value(key)) {
        return std::unexpected("the request target or key is not wire-safe");
    }
    std::string request =
        "GET " + url.target + " HTTP/1.1\r\nHost: " + url.host_header +
        "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + std::string(key) +
        "\r\nSec-WebSocket-Version: 13\r\n";
    for (const auto& [name, value] : extra) {
        if (!valid_header_name(name) || !valid_header_value(value)) {
            return std::unexpected("a handshake header is not wire-safe");
        }
        if (owned_by_handshake(name)) {
            return std::unexpected("the handshake owns the header `" + name + "`");
        }
        request += name + ": " + value + "\r\n";
    }
    request += "\r\n";
    return request;
}

WebSocketUpgradeResult check_websocket_upgrade(std::string_view bytes, std::string_view key) {
    WebSocketUpgradeResult result;
    const std::size_t end = bytes.find("\r\n\r\n");
    if (end == std::string_view::npos) {
        result.status = bytes.size() > kMaxUpgradeResponseHead ? WebSocketUpgrade::NotSwitching
                                                               : WebSocketUpgrade::Incomplete;
        return result;
    }
    const std::string_view head = bytes.substr(0, end + 2); // keeps the last CRLF as a terminator
    result.head_bytes = end + 4;
    if (result.head_bytes > kMaxUpgradeResponseHead) {
        result.status = WebSocketUpgrade::NotSwitching;
        return result;
    }
    const std::size_t line_end = head.find("\r\n");
    const std::string_view status_line = head.substr(0, line_end);
    // "HTTP/1.1 101 Switching Protocols"
    const std::size_t space = status_line.find(' ');
    if (!status_line.starts_with("HTTP/1.") || space == std::string_view::npos) {
        result.status = WebSocketUpgrade::NotSwitching;
        return result;
    }
    const std::string_view code = status_line.substr(space + 1, 3);
    std::from_chars(code.data(), code.data() + code.size(), result.http_status);
    if (result.http_status != 101) {
        result.status = WebSocketUpgrade::NotSwitching;
        return result;
    }
    bool upgrade = false;
    bool connection = false;
    std::string accept;
    std::string_view lines = head.substr(line_end + 2);
    while (!lines.empty()) {
        const std::size_t eol = lines.find("\r\n");
        const std::string_view line = lines.substr(0, eol);
        lines.remove_prefix(eol == std::string_view::npos ? lines.size() : eol + 2);
        const std::size_t colon = line.find(':');
        if (colon == std::string_view::npos) {
            continue;
        }
        const std::string name = lower(trim(line.substr(0, colon)));
        const std::string_view value = trim(line.substr(colon + 1));
        if (name == "upgrade") {
            upgrade = upgrade || has_token(value, "websocket");
        } else if (name == "connection") {
            connection = connection || has_token(value, "upgrade");
        } else if (name == "sec-websocket-accept") {
            accept = std::string(value);
        }
    }
    if (!upgrade || !connection) {
        result.status = WebSocketUpgrade::MissingUpgrade;
    } else if (accept != websocket_accept_for(key)) {
        result.status = WebSocketUpgrade::BadAccept;
    } else {
        result.status = WebSocketUpgrade::Accepted;
    }
    return result;
}

} // namespace tessera::appfw
