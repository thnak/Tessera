// SPDX-License-Identifier: MIT

#include "tessera/appfw/host_override.hpp"
#include "tessera/appfw/net_types.hpp"
#include "tessera/diagnostics/log.hpp"

#include <algorithm>
#include <deque>
#include <utility>

namespace tessera::appfw {
namespace {

// Rewritten cleartext URLs remembered for the transport's permission check. A request is
// submitted right after its interceptors ran, so a few are enough.
constexpr std::size_t kMaxCleartextUrls = 256;
constexpr std::size_t kMaxActive = 8;

using Tokens = std::vector<std::optional<SecretBytes>>; // one per rule

struct Candidate {
    HostOverrideTable table;
    Tokens tokens;
    std::string text;
    std::size_t pending = 0;
    bool failed = false;
};

std::string authority(const std::string& host, std::optional<std::uint16_t> port) {
    return port ? host + ":" + std::to_string(*port) : host;
}

std::string header_value(const HostOverrideAuth& auth, std::string_view token) {
    std::string value = auth.scheme.empty() ? std::string() : auth.scheme + " ";
    value.append(token);
    return value;
}

} // namespace

struct HostOverrideService::Impl : std::enable_shared_from_this<HostOverrideService::Impl> {
    explicit Impl(HostOverrideHost host_in)
        : host(host_in),
          changes(host.scheduler, 0) {}

    HostOverrideHost host;
    HostOverrideTable table;
    Tokens tokens;
    bool loaded = false;             // a table is in force
    std::optional<std::string> seen; // the text it, or the refused one, came from
    std::uint64_t sequence = 0;      // the newest candidate; older secret replies are dropped
    std::optional<std::string> error;
    std::vector<ActiveOverride> active;
    Observable<std::uint64_t> changes;
    std::uint64_t change_count = 0;
    std::deque<std::string> cleartext;
    // The header of the last rewrite, set again after the application's interceptors.
    std::string last_url;
    std::string last_header;
    std::string last_value;
    Observable<std::uint64_t>::Subscription subscription;

    void report(std::string message) {
        if (error == message) {
            return;
        }
        error = message;
        if (host.logger != nullptr) {
            host.logger->log(diagnostics::LogLevel::Warn, diagnostics::LogCategory::Security,
                             "host override: " + message);
        }
    }

    void adopt(Candidate& candidate) {
        table = std::move(candidate.table);
        tokens = std::move(candidate.tokens);
        seen = std::move(candidate.text);
        loaded = true;
    }

    void update() {
        const auto snapshot = host.config.current();
        const auto text = snapshot->get(kHostOverrideKey);
        if (!text) {
            // No rule file: the layer is off.
            ++sequence;
            table = {};
            tokens.clear();
            seen.reset();
            error.reset();
            loaded = false;
            return;
        }
        if (seen && *seen == *text) {
            return;
        }
        auto parsed = HostOverrideTable::parse(*text);
        if (!parsed) {
            ++sequence;
            seen = std::string(*text);
            report(parsed.error());
            return;
        }
        auto candidate = std::make_shared<Candidate>();
        candidate->table = std::move(*parsed);
        candidate->text = std::string(*text);
        candidate->tokens.resize(candidate->table.rules().size());
        const auto& rules = candidate->table.rules();
        for (std::size_t index = 0; index < rules.size(); ++index) {
            const auto& auth = rules[index].auth;
            if (!auth) {
                continue;
            }
            const std::string where = "rules[" + std::to_string(index) + "]";
            if (auth->token_secret) {
                if (host.secrets == nullptr) {
                    report(where + " names a secret but no secret store is provided");
                    return;
                }
                ++candidate->pending;
            } else if (!snapshot->get(auth->token_key)) {
                // Not remembered in `seen`: a later config change may set the key.
                ++sequence;
                report(where + " names a token key that is undeclared or unset");
                return;
            }
        }
        fetch(std::move(candidate));
    }

    void fetch(std::shared_ptr<Candidate> candidate) {
        const std::uint64_t number = ++sequence;
        if (candidate->pending == 0) {
            error.reset();
            adopt(*candidate);
            return;
        }
        std::vector<std::pair<std::size_t, SecretKey>> wanted;
        const auto& rules = candidate->table.rules();
        for (std::size_t index = 0; index < rules.size(); ++index) {
            if (rules[index].auth && rules[index].auth->token_secret) {
                wanted.emplace_back(index, *rules[index].auth->token_secret);
            }
        }
        // With nothing in force yet, redirect at once and attach tokens as they arrive: waiting
        // would send the request to the real host.
        const bool first = !loaded;
        if (first) {
            table = candidate->table;
            tokens.clear();
            tokens.resize(table.rules().size());
            seen = candidate->text;
            loaded = true;
        }
        for (auto& [index, key] : wanted) {
            const bool posted = host.secrets->get(
                std::move(key), {},
                [weak = weak_from_this(), candidate, number, first,
                 index](std::expected<SecretBytes, SecretError> result) {
                    if (auto self = weak.lock(); self && self->sequence == number) {
                        self->deliver(*candidate, index, std::move(result), first);
                    }
                });
            if (!posted) {
                candidate->failed = true;
                report("the secret store refused a token request");
            }
        }
    }

    void deliver(Candidate& candidate, std::size_t index,
                 std::expected<SecretBytes, SecretError> result, bool first) {
        --candidate.pending;
        if (!result) {
            candidate.failed = true;
            report("rules[" + std::to_string(index) +
                   "]: the secret could not be read: " + describe_secret_error(result.error()));
        } else if (first) {
            tokens[index] = std::move(*result);
        } else {
            candidate.tokens[index] = std::move(*result);
        }
        if (!first && candidate.pending == 0 && !candidate.failed) {
            error.reset();
            adopt(candidate);
        }
    }

    void record(const HostOverrideRule& rule, const NetUrl& target, bool authenticated) {
        const bool default_port = !rule.target_port;
        ActiveOverride entry{
            authority(rule.host, rule.port),
            target.scheme + "://" +
                authority(target.host, default_port ? std::nullopt : rule.target_port),
            authenticated};
        if (std::ranges::find(active, entry) != active.end()) {
            return;
        }
        // The newest stays visible; the banner is bounded.
        if (active.size() == kMaxActive) {
            active.erase(active.begin());
        }
        active.push_back(std::move(entry));
        changes.set(++change_count);
    }

    void rewrite(NetRequest& request) {
        last_url.clear();
        last_header.clear();
        last_value.clear();
        if (!loaded) {
            return;
        }
        const auto url = parse_url(request.url);
        if (!url) {
            return;
        }
        const HostOverrideRule* rule = table.match(*url);
        if (rule == nullptr) {
            return;
        }
        NetUrl target = *url;
        target.scheme = rule->target_scheme;
        target.host = rule->target_host;
        target.port = rule->target_port.value_or(target.scheme == "http" ? kHttpDefaultPort
                                                                         : kHttpsDefaultPort);
        target.userinfo.clear();
        request.url = url_string(target);
        // Credentials meant for the real host must not reach the test one.
        for (const std::string_view name :
             {"authorization", "cookie", "proxy-authorization", "host"}) {
            remove_header(request.headers, name);
        }
        last_url = request.url;
        bool authenticated = false;
        if (rule->auth) {
            const auto index = static_cast<std::size_t>(rule - table.rules().data());
            std::string value;
            if (rule->auth->token_secret) {
                if (tokens[index]) {
                    const auto bytes = tokens[index]->bytes();
                    value = header_value(
                        *rule->auth, {reinterpret_cast<const char*>(bytes.data()), bytes.size()});
                }
            } else if (const auto token = host.config.current()->get(rule->auth->token_key)) {
                value = header_value(*rule->auth, *token);
            }
            if (!value.empty()) {
                authenticated = true;
                last_header = rule->auth->header;
                last_value = value;
                set_header(request.headers, rule->auth->header, std::move(value));
            }
        }
        if (target.scheme == "http" && rule->allow_cleartext &&
            std::ranges::find(cleartext, request.url) == cleartext.end()) {
            if (cleartext.size() == kMaxCleartextUrls) {
                cleartext.pop_front();
            }
            cleartext.push_back(request.url);
        }
        record(*rule, target, authenticated);
    }

    void restore_header(NetRequest& request) {
        if (!last_header.empty() && request.url == last_url) {
            set_header(request.headers, last_header, std::move(last_value));
            last_header.clear();
        }
    }
};

HostOverrideService::HostOverrideService(HostOverrideHost host, HostOverrideOptions options)
    : impl_(std::make_shared<Impl>(host)) {
    if (!options.enabled || options.deterministic) {
        return; // never reads the rules, so never matches
    }
    impl_->subscription = host.config.changed().subscribe(
        [](void* context, const std::uint64_t&) { static_cast<Impl*>(context)->update(); },
        impl_.get());
    impl_->update();
}

HostOverrideService::~HostOverrideService() = default;

void HostOverrideService::install(InterceptorConfig& config) {
    config.request.insert(config.request.begin(),
                          [weak = std::weak_ptr(impl_)](NetRequest& request) {
                              if (auto self = weak.lock()) {
                                  self->rewrite(request);
                              }
                          });
    config.request.emplace_back([weak = std::weak_ptr(impl_)](NetRequest& request) {
        if (auto self = weak.lock()) {
            self->restore_header(request);
        }
    });
}

std::function<bool(std::string_view)> HostOverrideService::cleartext_predicate() const {
    return [weak = std::weak_ptr(impl_)](std::string_view url) {
        const auto self = weak.lock();
        return self && std::ranges::find(self->cleartext, url) != self->cleartext.end();
    };
}

const std::vector<ActiveOverride>& HostOverrideService::active() const noexcept {
    return impl_->active;
}

Observable<std::uint64_t>& HostOverrideService::active_changed() noexcept {
    return impl_->changes;
}

std::size_t HostOverrideService::rule_count() const noexcept {
    return impl_->table.rules().size();
}

const std::optional<std::string>& HostOverrideService::last_error() const noexcept {
    return impl_->error;
}

} // namespace tessera::appfw
