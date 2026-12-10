// SPDX-License-Identifier: MIT

#include "tessera/appfw/signalr_negotiate.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/harness/json_value.hpp"

#include <cstdio>

namespace tessera::appfw {
namespace {

std::string percent_encode(std::string_view text) {
    std::string out;
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        const bool plain = (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') ||
                           (byte >= '0' && byte <= '9') || byte == '-' || byte == '.' ||
                           byte == '_' || byte == '~';
        if (plain) {
            out.push_back(c);
        } else {
            char hex[4];
            std::snprintf(hex, sizeof hex, "%%%02X", byte);
            out += hex;
        }
    }
    return out;
}

// Splits "scheme://authority/path?query" into the part before the query and the query ("" if none).
void split_query(std::string_view url, std::string& base, std::string& query) {
    const std::size_t mark = url.find('?');
    base = std::string(url.substr(0, mark));
    query = mark == std::string_view::npos ? std::string{} : std::string(url.substr(mark + 1));
}

std::string with_query(std::string base, const std::string& query, std::string_view added) {
    base += '?';
    if (!query.empty()) {
        base += query;
        base += '&';
    }
    base += added;
    return base;
}

std::string_view string_of(const harness::JsonValue& object, std::string_view key) {
    const harness::JsonValue* value = object.find(key);
    return value == nullptr ? std::string_view{} : value->as_string().value_or(std::string_view{});
}

} // namespace

std::string signalr_negotiate_url(std::string_view hub_url) {
    std::string base;
    std::string query;
    split_query(hub_url, base, query);
    while (!base.empty() && base.back() == '/') {
        base.pop_back();
    }
    return with_query(base + "/negotiate", query, "negotiateVersion=1");
}

std::expected<SignalRNegotiation, std::string> parse_signalr_negotiate(std::string_view body) {
    const auto parsed = harness::parse_json(body);
    if (!parsed.has_value() || !parsed->is_object()) {
        return std::unexpected("the negotiate answer is not a JSON object");
    }
    const harness::JsonValue& root = *parsed;
    if (const std::string_view error = string_of(root, "error"); !error.empty()) {
        return std::unexpected("the server refused the negotiation: " + std::string(error));
    }
    SignalRNegotiation out;
    if (const auto* version = root.find("negotiateVersion"); version != nullptr) {
        out.negotiate_version = static_cast<int>(version->as_integer().value_or(0));
    }
    out.redirect_url = std::string(string_of(root, "url"));
    out.access_token = std::string(string_of(root, "accessToken"));
    if (out.redirected()) {
        return out; // the transports belong to the redirect target's own answer
    }
    out.connection_id = std::string(string_of(root, "connectionId"));
    out.connection_token = std::string(string_of(root, "connectionToken"));
    if (out.connection_id.empty() && out.connection_token.empty()) {
        return std::unexpected("the negotiate answer has no connection id");
    }
    if (out.negotiate_version >= 1 && out.connection_token.empty()) {
        return std::unexpected("negotiate version 1 needs a connection token");
    }
    const auto* transports = root.find("availableTransports");
    if (transports != nullptr && transports->as_array() != nullptr) {
        for (const harness::JsonValue& item : *transports->as_array()) {
            if (string_of(item, "transport") == "WebSockets") {
                out.websockets_available = true;
            }
        }
    } else {
        out.websockets_available = true; // a server that lists none (negotiate version 0 minimal)
    }
    if (!out.websockets_available) {
        return std::unexpected("the server offers no WebSockets transport");
    }
    return out;
}

std::string signalr_connect_url(std::string_view hub_url, const SignalRNegotiation& negotiation,
                                std::string_view access_token) {
    std::string base;
    std::string query;
    split_query(hub_url, base, query);
    if (base.starts_with("https://")) {
        base.replace(0, 5, "wss");
    } else if (base.starts_with("http://")) {
        base.replace(0, 4, "ws");
    }
    const std::string& id = negotiation.connection_token.empty() ? negotiation.connection_id
                                                                 : negotiation.connection_token;
    std::string added = "id=" + percent_encode(id);
    if (!access_token.empty()) {
        added += "&access_token=" + percent_encode(access_token);
    }
    return with_query(base, query, added);
}

} // namespace tessera::appfw
