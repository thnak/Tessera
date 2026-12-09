// SPDX-License-Identifier: MIT
//
// The opt-in CookieJar (ADR-112): storage, matching, deletion, bounds, and the HttpService wrapper.

#include "appfw_live_support.hpp"
#include "tessera/appfw/cookie_jar.hpp"

namespace live_test {
namespace {

using appfw::CookieJar;

appfw::NetUrl url_of(std::string text) {
    return *appfw::parse_url(text);
}

void stores_and_sends_matching_cookies() {
    tessera::runtime::ManualClock clock;
    CookieJar jar(clock);
    expect(jar.store(url_of("https://api.example/v1/items"), "sid=abc; Path=/; HttpOnly"),
           "a session cookie is stored");
    expect(jar.store(url_of("https://api.example/v1/items"), "theme=dark; Path=/v1"),
           "a path cookie is stored");
    expect(jar.header_for("https://api.example/v1/x") == "theme=dark; sid=abc",
           "the longer path comes first");
    expect(jar.header_for("https://api.example/other") == "sid=abc", "path matching");
    expect(jar.header_for("https://other.example/v1/x").empty(),
           "host-only cookies stay on the host");
    expect(jar.header_for("https://api.example/v1x").find("theme") == std::string::npos,
           "a path prefix must end at a segment boundary");
}

void domain_secure_and_prefixes() {
    tessera::runtime::ManualClock clock;
    CookieJar jar(clock);
    expect(jar.store(url_of("https://a.example.com/"), "d=1; Domain=example.com"), "parent domain");
    expect(jar.header_for("https://b.example.com/") == "d=1", "shared with a sibling subdomain");
    expect(!jar.store(url_of("https://a.example.com/"), "x=1; Domain=other.com"),
           "a foreign Domain is refused");
    expect(!jar.store(url_of("https://a.example.com/"), "x=1; Domain=com"),
           "a bare label Domain is refused");
    expect(!jar.store(url_of("http://a.example.com/"), "s=1; Secure"),
           "a cleartext origin cannot set Secure");
    expect(jar.store(url_of("https://a.example.com/"), "s=1; Secure"), "https can");
    expect(jar.header_for("http://a.example.com/").find("s=1") == std::string::npos,
           "Secure is never sent over cleartext");
    expect(!jar.store(url_of("https://a.example.com/"), "__Secure-t=1"), "__Secure- needs Secure");
    expect(!jar.store(url_of("https://a.example.com/"), "__Host-t=1; Secure; Domain=example.com"),
           "__Host- must be host-only");
    expect(jar.store(url_of("https://a.example.com/"), "__Host-t=1; Secure; Path=/"),
           "a valid __Host- cookie");
    expect(!jar.store(url_of("https://a.example.com/"), "bad\r\nSet=1"), "control characters");
    expect(!jar.store(url_of("https://a.example.com/"), "=novalue"), "an empty name");
}

void expiry_deletion_and_bounds() {
    tessera::runtime::ManualClock clock;
    appfw::CookieJarConfig config;
    config.max_cookies = 2;
    CookieJar jar(clock, config);
    const auto url = url_of("https://api.example/");
    jar.store(url, "a=1; Max-Age=10");
    clock.advance(9.0);
    expect(jar.header_for("https://api.example/") == "a=1", "alive before Max-Age");
    clock.advance(1.0);
    expect(jar.header_for("https://api.example/").empty(), "gone at Max-Age");
    expect(jar.purge_expired() == 1 && jar.size() == 0, "purge drops it");

    jar.store(url, "a=1");
    expect(jar.store(url, "a=0; Max-Age=0") && jar.size() == 0, "Max-Age 0 deletes");
    jar.store(url, "a=1");
    jar.store(url, "a=2");
    expect(jar.size() == 1 && jar.header_for("https://api.example/") == "a=2", "same key replaces");
    jar.store(url, "b=1");
    jar.store(url, "c=1");
    expect(jar.size() == 2 && jar.header_for("https://api.example/") == "b=1; c=1",
           "the oldest cookie is evicted at the cap");
    jar.clear();
    expect(jar.size() == 0, "clear");
}

void wrapper_adds_and_learns() {
    net_test::Harness harness;
    tessera::runtime::ManualClock& clock = harness.clock;
    CookieJar jar(clock);
    appfw::CookieHttpService service(harness.client, jar);

    appfw::NetResponse login = net_test::response_with(200, "ok");
    login.headers.emplace_back("Set-Cookie", "sid=xyz; Path=/; Max-Age=60");
    login.headers.emplace_back("set-cookie", "t=1; Path=/");
    harness.fake.push_response(login);
    bool done = false;
    auto ticket = service.submit(net_test::request_for("https://api.example/login"), {},
                                 [&done](appfw::NetResult) { done = true; });
    expect(ticket.has_value(), "submit accepted");
    net_test::pump(harness);
    expect(done && jar.size() == 2, "Set-Cookie headers of the response are stored");

    harness.fake.push_response(net_test::response_with(200, "ok"));
    (void)service.submit(net_test::request_for("https://api.example/me"), {},
                         [](appfw::NetResult) {});
    net_test::pump(harness);
    const auto& received = harness.fake.received();
    const std::string* cookie = appfw::find_header(received.back().headers, "Cookie");
    expect(cookie != nullptr && *cookie == "sid=xyz; t=1", "the next request carries the jar");

    appfw::NetRequest explicit_cookie = net_test::request_for("https://api.example/me");
    explicit_cookie.headers.emplace_back("Cookie", "mine=1");
    harness.fake.push_response(net_test::response_with(200, "ok"));
    (void)service.submit(std::move(explicit_cookie), {}, [](appfw::NetResult) {});
    net_test::pump(harness);
    expect(*appfw::find_header(harness.fake.received().back().headers, "Cookie") == "mine=1",
           "a caller-set Cookie header wins");
}

} // namespace

int run_cookie_tests() {
    stores_and_sends_matching_cookies();
    domain_secure_and_prefixes();
    expiry_deletion_and_bounds();
    wrapper_adds_and_learns();
    return net_test::g_failures;
}

} // namespace live_test
