// SPDX-License-Identifier: MIT
//
// The rule document of the dev-only host override. Every error text names a rule number and a
// member; none repeats a value, so a token pasted into the file by mistake is not echoed.

#include "tessera/appfw/host_override.hpp"
#include "tessera/appfw/net_types.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/harness/json_value.hpp"

#include <algorithm>
#include <initializer_list>
#include <utility>

namespace tessera::appfw {
namespace {

using harness::JsonValue;
using Check = std::expected<void, std::string>;

Check only_members(const JsonValue& node, std::string_view where,
                   std::initializer_list<std::string_view> names) {
    const JsonValue::Object* object = node.as_object();
    if (object == nullptr) {
        return std::unexpected(std::string(where) + " must be an object");
    }
    for (const auto& [name, value] : *object) {
        if (std::ranges::find(names, std::string_view(name)) == names.end()) {
            // The name is not repeated: it could be a pasted secret.
            return std::unexpected(std::string(where) + " has an unknown member");
        }
    }
    return {};
}

std::string text_member(const JsonValue& node, std::string_view name) {
    const JsonValue* found = node.find(name);
    if (found == nullptr) {
        return {};
    }
    const auto text = found->as_string();
    return text ? std::string(*text) : std::string();
}

std::string lower(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

// A bare host name or bracketed IPv6 literal: what the URL parser takes, and nothing around it.
bool valid_host(const std::string& host) {
    const auto url = parse_url("https://" + host + "/");
    return url && url->host == host && url->userinfo.empty() && url->port == 443 &&
           url->path == "/" && url->query.empty();
}

std::expected<std::optional<std::uint16_t>, std::string> port_member(const JsonValue& node,
                                                                     std::string_view where) {
    const JsonValue* found = node.find("port");
    if (found == nullptr) {
        return std::optional<std::uint16_t>{};
    }
    const auto value = found->as_integer();
    if (!value || *value < 1 || *value > 65535) {
        return std::unexpected(std::string(where) + ".port must be 1 to 65535");
    }
    return std::optional<std::uint16_t>(static_cast<std::uint16_t>(*value));
}

Check read_auth(const JsonValue& node, const std::string& where, HostOverrideRule& rule) {
    if (Check check = only_members(node, where, {"header", "scheme", "token"}); !check) {
        return check;
    }
    HostOverrideAuth auth;
    auth.header = text_member(node, "header");
    auth.scheme = text_member(node, "scheme");
    if (!valid_header_name(auth.header)) {
        return std::unexpected(where + ".header must be a header name");
    }
    if (!auth.scheme.empty() && !valid_header_name(auth.scheme)) {
        return std::unexpected(where + ".scheme must be one word");
    }
    const std::string bad_token =
        where + ".token must be a reference, {\"env\": key} or "
                "{\"secret\": {\"service\", \"account\"}}, never the token itself";
    const JsonValue* token = node.find("token");
    if (token == nullptr || !only_members(*token, where, {"env", "secret"}) || token->size() != 1) {
        return std::unexpected(bad_token);
    }
    if (token->find("env") != nullptr) {
        auth.token_key = text_member(*token, "env");
        if (!is_valid_config_key(auth.token_key)) {
            return std::unexpected(bad_token);
        }
    } else {
        const JsonValue& secret = *token->find("secret");
        if (!only_members(secret, where, {"service", "account"})) {
            return std::unexpected(bad_token);
        }
        SecretKey key{text_member(secret, "service"), text_member(secret, "account")};
        if (!is_valid_secret_key(key)) {
            return std::unexpected(bad_token);
        }
        auth.token_secret = std::move(key);
    }
    rule.auth = std::move(auth);
    return {};
}

Check read_rule(const JsonValue& node, const std::string& where, HostOverrideRule& rule) {
    if (Check check = only_members(node, where, {"match", "rewrite", "allowCleartext", "auth"});
        !check) {
        return check;
    }
    const JsonValue* match = node.find("match");
    const JsonValue* rewrite = node.find("rewrite");
    if (match == nullptr || rewrite == nullptr) {
        return std::unexpected(where + " needs match and rewrite");
    }
    if (Check check = only_members(*match, where + ".match", {"host", "port", "pathPrefix"});
        !check) {
        return check;
    }
    if (Check check = only_members(*rewrite, where + ".rewrite", {"scheme", "host", "port"});
        !check) {
        return check;
    }
    rule.host = lower(text_member(*match, "host"));
    rule.target_host = lower(text_member(*rewrite, "host"));
    rule.target_scheme = text_member(*rewrite, "scheme");
    rule.path_prefix = text_member(*match, "pathPrefix");
    if (!valid_host(rule.host)) {
        return std::unexpected(where + ".match.host must be a host name");
    }
    if (!valid_host(rule.target_host)) {
        return std::unexpected(where + ".rewrite.host must be a host name");
    }
    if (match->find("pathPrefix") != nullptr && !rule.path_prefix.starts_with('/')) {
        return std::unexpected(where + ".match.pathPrefix must start with '/'");
    }
    if (rule.target_scheme != "https" && rule.target_scheme != "http") {
        return std::unexpected(where + ".rewrite.scheme must be http or https");
    }
    const auto port = port_member(*match, where + ".match");
    const auto target_port = port_member(*rewrite, where + ".rewrite");
    if (!port) {
        return std::unexpected(port.error());
    }
    if (!target_port) {
        return std::unexpected(target_port.error());
    }
    rule.port = *port;
    rule.target_port = *target_port;
    if (const JsonValue* cleartext = node.find("allowCleartext")) {
        const auto flag = cleartext->as_bool();
        if (!flag) {
            return std::unexpected(where + ".allowCleartext must be a boolean");
        }
        rule.allow_cleartext = *flag;
    }
    if (rule.target_scheme == "http" && !rule.allow_cleartext) {
        return std::unexpected(where + " rewrites to http and needs \"allowCleartext\": true");
    }
    if (const JsonValue* auth = node.find("auth")) {
        return read_auth(*auth, where + ".auth", rule);
    }
    return {};
}

bool path_matches(std::string_view path, std::string_view prefix) noexcept {
    if (prefix.empty()) {
        return true;
    }
    if (!path.starts_with(prefix)) {
        return false;
    }
    // Whole segments: "/v1" is not a prefix of "/v10".
    return prefix.ends_with('/') || path.size() == prefix.size() || path[prefix.size()] == '/';
}

} // namespace

std::expected<HostOverrideTable, std::string> HostOverrideTable::parse(std::string_view json) {
    const auto parsed = harness::parse_json(json);
    if (!parsed) {
        return std::unexpected(std::string("the rule file is not valid JSON"));
    }
    if (Check check = only_members(*parsed, "the rule file", {"rules"}); !check) {
        return std::unexpected(check.error());
    }
    const JsonValue* list = parsed->find("rules");
    const JsonValue::Array* rules = list != nullptr ? list->as_array() : nullptr;
    if (rules == nullptr || rules->size() > kMaxHostOverrideRules) {
        return std::unexpected(std::string("`rules` must be an array of at most 32 rules"));
    }
    HostOverrideTable table;
    for (std::size_t index = 0; index < rules->size(); ++index) {
        HostOverrideRule rule;
        const std::string where = "rules[" + std::to_string(index) + "]";
        if (Check check = read_rule((*rules)[index], where, rule); !check) {
            return std::unexpected(check.error());
        }
        table.rules_.push_back(std::move(rule));
    }
    return table;
}

const HostOverrideRule* HostOverrideTable::match(const NetUrl& url) const noexcept {
    const HostOverrideRule* best = nullptr;
    const auto rank = [](const HostOverrideRule& rule) {
        return std::pair(rule.path_prefix.size(), rule.port.has_value());
    };
    for (const HostOverrideRule& rule : rules_) {
        if (rule.host != url.host || (rule.port && *rule.port != url.port) ||
            !path_matches(url.path, rule.path_prefix)) {
            continue;
        }
        if (best == nullptr || rank(rule) > rank(*best)) {
            best = &rule;
        }
    }
    return best;
}

} // namespace tessera::appfw
