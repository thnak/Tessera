// SPDX-License-Identifier: MIT
//
// Dev-only host override (docs/specs/host-override-v1.md, issue #1899): redirects matching
// requests to a test server and attaches test credentials, from a rule file read through
// `Config`. This header and its library exist only in a build configured with
// `TESSERA_BUILD_HOST_OVERRIDE=ON`; a shipped build contains none of it.
//
// A token is always a reference (a declared config key, or a `SecretStore` entry), never a literal
// in the rule file, and it is never logged, shown on the banner or put into a diagnostic.
//
// UI thread only.

#pragma once

#include "tessera/appfw/config.hpp"
#include "tessera/appfw/http_interceptors.hpp"
#include "tessera/appfw/net_url.hpp"
#include "tessera/appfw/secret_store.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

// The config key the rule document is read from; declare it and add a `TextFileConfigSource`.
inline constexpr std::string_view kHostOverrideKey = "net.overrides";

inline constexpr std::size_t kMaxHostOverrideRules = 32;

struct HostOverrideAuth {
    std::string header;
    std::string scheme; // "Bearer"; empty sends the token alone
    // Exactly one of the two.
    std::string token_key; // a declared config key
    std::optional<SecretKey> token_secret;
};

struct HostOverrideRule {
    std::string host; // lower case
    std::optional<std::uint16_t> port;
    std::string path_prefix; // empty matches every path
    std::string target_scheme;
    std::string target_host;
    std::optional<std::uint16_t> target_port; // empty: the scheme's default
    bool allow_cleartext = false;
    std::optional<HostOverrideAuth> auth;
};

class HostOverrideTable {
public:
    HostOverrideTable() = default;

    // Parses the rule document. The error is a sentence naming the rule and the member at fault,
    // never a value of the file.
    [[nodiscard]] static std::expected<HostOverrideTable, std::string> parse(std::string_view json);

    // The matching rule with the longest path prefix; among equals one naming a port wins, then
    // file order. Null when none matches.
    [[nodiscard]] const HostOverrideRule* match(const NetUrl& url) const noexcept;

    [[nodiscard]] const std::vector<HostOverrideRule>& rules() const noexcept {
        return rules_;
    }

private:
    std::vector<HostOverrideRule> rules_;
};

// One override that has matched a request in this session, as the banner shows it.
struct ActiveOverride {
    std::string from; // the original host, with its port when the rule names one
    std::string to;   // scheme://host[:port]
    bool auth_attached = false;

    [[nodiscard]] bool operator==(const ActiveOverride&) const = default;
};

struct HostOverrideOptions {
    // `net.overrides.enabled` of tessera.json.
    bool enabled = true;
    // A deterministic or golden run ignores overrides entirely, like user tunables.
    bool deterministic = false;
};

// Borrowed; all must outlive the service. `secrets` may be null: a rule naming a secret is then
// invalid.
struct HostOverrideHost {
    Config& config;
    ui::UpdateScheduler& scheduler;
    SecretStore* secrets = nullptr;
    diagnostics::Logger* logger = nullptr;
};

class HostOverrideService {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.hostOverride");

    // Reads the current rules and follows every change. A rule document that does not validate
    // keeps the last good table and logs why.
    explicit HostOverrideService(HostOverrideHost host, HostOverrideOptions options = {});
    ~HostOverrideService();

    HostOverrideService(const HostOverrideService&) = delete;
    HostOverrideService& operator=(const HostOverrideService&) = delete;

    // Puts the rewrite before every interceptor already in `config` (so authentication sees the
    // rewritten host) and, after them, sets the matched rule's own header again so an application
    // interceptor cannot replace it. Call after adding the application's interceptors.
    void install(InterceptorConfig& config);

    // For `NetClientConfig::allow_cleartext_for`: true only for a URL this service rewrote to
    // `http` under a rule with `allowCleartext`.
    [[nodiscard]] std::function<bool(std::string_view url)> cleartext_predicate() const;

    // The overrides that have matched at least once in this session.
    [[nodiscard]] const std::vector<ActiveOverride>& active() const noexcept;
    [[nodiscard]] Observable<std::uint64_t>& active_changed() noexcept;

    [[nodiscard]] std::size_t rule_count() const noexcept;
    [[nodiscard]] const std::optional<std::string>& last_error() const noexcept;

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

} // namespace tessera::appfw
