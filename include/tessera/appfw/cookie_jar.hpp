// SPDX-License-Identifier: MIT
//
// `CookieJar` and `CookieHttpService`: the OPT-IN cookie jar of ADR-112 (issue #1535). The net
// module has no implicit jar (networking-v1 non-goal, ADR-052); an app that talks to a
// cookie-session backend wraps its `HttpService` in `CookieHttpService` and shares one `CookieJar`.
// Nothing else changes: without the wrapper no cookie is stored or sent.
//
// Deliberate scope (a native app, not a browser):
//   * in memory only. Nothing is persisted, so no cookie outlives the process; a persistent session
//     belongs in the secret store, not here;
//   * RFC 6265 storage and matching for Domain, Path, Max-Age, Secure, HttpOnly (kept,
//   informational:
//     there is no script to hide it from), the `__Secure-` and `__Host-` prefixes, replacement by
//     (name, domain, path) and Max-Age <= 0 deletion. `Expires` and `SameSite` are ignored: a
//     cookie without Max-Age is a session cookie (bounded by the process), and every request is
//     first-party from the app, so SameSite has nothing to decide;
//   * no public-suffix list: a `Domain` attribute must domain-match the request host and contain a
//     dot (or equal the host), which refuses `Domain=com` but cannot refuse `Domain=co.uk`;
//   * bounded: at most `max_cookies` (oldest evicted) and `max_cookie_bytes` per cookie;
//   * Set-Cookie is read from the FINAL response of a request only, because `NetClient` follows
//     redirects internally; the `Cookie` header the wrapper adds is dropped by `NetClient` on a
//     cross-origin redirect (net_redirect.cpp), so the jar cannot leak across origins;
//   * a caller-set `Cookie` header is left alone, and cookie values never appear in diagnostics.
//
// UI-thread object. Time comes from the injected clock.
#pragma once

#include "tessera/appfw/http_service.hpp"
#include "tessera/appfw/net_types.hpp"
#include "tessera/appfw/net_url.hpp"
#include "tessera/runtime/clock.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

struct CookieJarConfig {
    std::size_t max_cookies = 256;
    std::size_t max_cookie_bytes = 4096; // name + value + attributes of one Set-Cookie
};

class CookieJar {
public:
    explicit CookieJar(runtime::Clock& clock, CookieJarConfig config = {}) noexcept
        : clock_(&clock),
          config_(config) {}

    // One Set-Cookie value received for a response from `url`. True when it was stored or deleted
    // an existing cookie; false when it was refused.
    bool store(const NetUrl& url, std::string_view set_cookie);
    // Every Set-Cookie header of a response from `response_url`. Returns how many were accepted.
    std::size_t store_response(std::string_view response_url, const NetHeaders& headers);

    // The `Cookie` header value for a request to `url` ("a=1; b=2"), empty when none match.
    [[nodiscard]] std::string header_for(std::string_view url) const;

    void clear() noexcept {
        cookies_.clear();
    }
    // Drops expired cookies; returns how many.
    std::size_t purge_expired();
    [[nodiscard]] std::size_t size() const noexcept {
        return cookies_.size();
    }

private:
    struct Cookie {
        std::string name;
        std::string value;
        std::string domain;
        std::string path;
        bool host_only = true;
        bool secure = false;
        bool http_only = false;
        std::optional<double> expires_at;
        std::uint64_t created = 0;
    };

    [[nodiscard]] bool expired(const Cookie& cookie) const;

    runtime::Clock* clock_;
    CookieJarConfig config_;
    std::vector<Cookie> cookies_;
    std::uint64_t next_created_ = 1;
};

// `HttpService` decorator: adds the jar's `Cookie` header before a request and stores the final
// response's `Set-Cookie` headers. `send` adds the header only (like `InterceptedHttpService`, the
// jar learns from the `submit` path, which is what the data layer uses).
class CookieHttpService final : public HttpService {
public:
    // Both borrowed; they must outlive the wrapper and every request it submitted.
    CookieHttpService(HttpService& inner, CookieJar& jar) noexcept
        : inner_(&inner),
          jar_(&jar) {}

    [[nodiscard]] runtime::Task<NetResult> send(NetRequest request,
                                                runtime::CancellationToken token) override;
    [[nodiscard]] std::expected<NetTicket, NetError>
    submit(NetRequest request, runtime::CancellationToken token, Callback on_done) override;
    bool cancel(NetTicket ticket) override;

private:
    void attach(NetRequest& request) const;

    HttpService* inner_;
    CookieJar* jar_;
};

} // namespace tessera::appfw
