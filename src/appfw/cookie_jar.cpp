// SPDX-License-Identifier: MIT

#include "tessera/appfw/cookie_jar.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <utility>

namespace tessera::appfw {
namespace {

std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool has_control(std::string_view text) {
    return std::any_of(text.begin(), text.end(), [](unsigned char c) {
        return c == 0 || c == '\r' || c == '\n';
    });
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

bool domain_match(std::string_view host, std::string_view domain, bool host_only) {
    if (host == domain) {
        return true;
    }
    if (host_only || host.size() <= domain.size() || host.front() == '[') {
        return false;
    }
    return host.substr(host.size() - domain.size()) == domain &&
           host[host.size() - domain.size() - 1] == '.';
}

// RFC 6265 section 5.1.4.
bool path_match(std::string_view request_path, std::string_view cookie_path) {
    if (request_path == cookie_path) {
        return true;
    }
    if (!starts_with(request_path, cookie_path)) {
        return false;
    }
    return cookie_path.back() == '/' || request_path[cookie_path.size()] == '/';
}

std::string default_path(std::string_view request_path) {
    const std::size_t last = request_path.rfind('/');
    if (request_path.empty() || request_path.front() != '/' || last == 0 ||
        last == std::string_view::npos) {
        return "/";
    }
    return std::string(request_path.substr(0, last));
}

} // namespace

bool CookieJar::expired(const Cookie& cookie) const {
    return cookie.expires_at.has_value() && clock_->now_seconds() >= *cookie.expires_at;
}

bool CookieJar::store(const NetUrl& url, std::string_view set_cookie) {
    if (set_cookie.size() > config_.max_cookie_bytes || has_control(set_cookie)) {
        return false;
    }
    const std::size_t first_semicolon = set_cookie.find(';');
    const std::string_view pair = trim(set_cookie.substr(0, first_semicolon));
    const std::size_t equals = pair.find('=');
    if (equals == std::string_view::npos) {
        return false;
    }
    Cookie cookie;
    cookie.name = std::string(trim(pair.substr(0, equals)));
    cookie.value = std::string(trim(pair.substr(equals + 1)));
    if (cookie.name.empty()) {
        return false;
    }
    cookie.domain = url.host;
    cookie.path = default_path(url.path);

    std::optional<std::int64_t> max_age;
    bool domain_given = false;
    std::string_view rest = first_semicolon == std::string_view::npos
                                ? std::string_view{}
                                : set_cookie.substr(first_semicolon + 1);
    while (!rest.empty()) {
        const std::size_t cut = rest.find(';');
        const std::string_view attribute = trim(rest.substr(0, cut));
        rest = cut == std::string_view::npos ? std::string_view{} : rest.substr(cut + 1);
        const std::size_t eq = attribute.find('=');
        const std::string key = lower(trim(attribute.substr(0, eq)));
        const std::string_view value =
            eq == std::string_view::npos ? std::string_view{} : trim(attribute.substr(eq + 1));
        if (key == "secure") {
            cookie.secure = true;
        } else if (key == "httponly") {
            cookie.http_only = true;
        } else if (key == "path") {
            if (!value.empty() && value.front() == '/') {
                cookie.path = std::string(value);
            }
        } else if (key == "domain") {
            std::string domain = lower(value);
            if (!domain.empty() && domain.front() == '.') {
                domain.erase(0, 1);
            }
            if (domain.empty()) {
                continue;
            }
            // No public-suffix list: a bare label is refused unless it is the host itself.
            if (domain != url.host &&
                (domain.find('.') == std::string::npos || !domain_match(url.host, domain, false))) {
                return false;
            }
            cookie.domain = std::move(domain);
            domain_given = true;
        } else if (key == "max-age") {
            std::int64_t parsed = 0;
            const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
            if (result.ec == std::errc{} && result.ptr == value.data() + value.size()) {
                max_age = parsed;
            }
        }
    }
    cookie.host_only = !domain_given;

    const bool https = url.scheme == "https";
    if (cookie.secure && !https) {
        return false; // an insecure origin may not set a Secure cookie
    }
    if (starts_with(cookie.name, "__Secure-") && !cookie.secure) {
        return false;
    }
    if (starts_with(cookie.name, "__Host-") &&
        (!cookie.secure || !cookie.host_only || cookie.path != "/")) {
        return false;
    }

    const auto same = [&](const Cookie& other) {
        return other.name == cookie.name && other.domain == cookie.domain &&
               other.path == cookie.path;
    };
    if (max_age.has_value()) {
        if (*max_age <= 0) {
            return std::erase_if(cookies_, same) > 0;
        }
        cookie.expires_at = clock_->now_seconds() + static_cast<double>(*max_age);
    }
    cookie.created = next_created_++;
    // A replacement keeps its original creation order (RFC 6265 section 5.3 step 11).
    for (Cookie& existing : cookies_) {
        if (same(existing)) {
            cookie.created = existing.created;
            existing = std::move(cookie);
            return true;
        }
    }
    purge_expired();
    if (cookies_.size() >= config_.max_cookies) {
        const auto oldest = std::min_element(cookies_.begin(), cookies_.end(),
                                             [](const Cookie& a, const Cookie& b) {
                                                 return a.created < b.created;
                                             });
        cookies_.erase(oldest);
    }
    cookies_.push_back(std::move(cookie));
    return true;
}

std::size_t CookieJar::store_response(std::string_view response_url, const NetHeaders& headers) {
    const auto url = parse_url(response_url);
    if (!url.has_value()) {
        return 0;
    }
    std::size_t accepted = 0;
    for (const auto& [name, value] : headers) {
        if (header_name_equals(name, "set-cookie") && store(*url, value)) {
            ++accepted;
        }
    }
    return accepted;
}

std::string CookieJar::header_for(std::string_view request_url) const {
    const auto url = parse_url(request_url);
    if (!url.has_value()) {
        return {};
    }
    std::vector<const Cookie*> matched;
    for (const Cookie& cookie : cookies_) {
        if (!expired(cookie) && domain_match(url->host, cookie.domain, cookie.host_only) &&
            path_match(url->path, cookie.path) && (!cookie.secure || url->scheme == "https")) {
            matched.push_back(&cookie);
        }
    }
    std::sort(matched.begin(), matched.end(), [](const Cookie* a, const Cookie* b) {
        if (a->path.size() != b->path.size()) {
            return a->path.size() > b->path.size();
        }
        return a->created < b->created;
    });
    std::string header;
    for (const Cookie* cookie : matched) {
        if (!header.empty()) {
            header += "; ";
        }
        header += cookie->name + "=" + cookie->value;
    }
    return header;
}

std::size_t CookieJar::purge_expired() {
    return std::erase_if(cookies_, [this](const Cookie& cookie) { return expired(cookie); });
}

void CookieHttpService::attach(NetRequest& request) const {
    if (has_header(request.headers, "cookie")) {
        return;
    }
    std::string header = jar_->header_for(request.url);
    if (!header.empty()) {
        request.headers.emplace_back("Cookie", std::move(header));
    }
}

runtime::Task<NetResult> CookieHttpService::send(NetRequest request,
                                                 runtime::CancellationToken token) {
    attach(request);
    return inner_->send(std::move(request), std::move(token));
}

std::expected<NetTicket, NetError> CookieHttpService::submit(NetRequest request,
                                                             runtime::CancellationToken token,
                                                             Callback on_done) {
    attach(request);
    std::string url = request.url;
    CookieJar* jar = jar_;
    return inner_->submit(
        std::move(request), std::move(token),
        [jar, url = std::move(url), on_done = std::move(on_done)](NetResult result) {
            if (result.has_value()) {
                jar->store_response(result->final_url.empty() ? url : result->final_url,
                                    result->headers);
            }
            on_done(std::move(result));
        });
}

bool CookieHttpService::cancel(NetTicket ticket) {
    return inner_->cancel(ticket);
}

} // namespace tessera::appfw
