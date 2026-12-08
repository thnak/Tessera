// SPDX-License-Identifier: MIT
//
// `InterceptedHttpService`: request interceptors and a single-flight 401 refresh around any
// `HttpService` (ADR-108, ADR-075 section 1: a developer wraps the default service; this is the
// wrapper the data layer ships so the common cases are not hand-written per app).
//
//   * Request interceptors run in order on a copy of the request before every attempt: an
//     `Accept-Language` header, a `Bearer` token read at send time, a tenant header. They are
//     plain functions, so a test drives them with no clock and no network.
//   * Refresh: when a response carries `refresh_status` (401 by default) and a refresh function is
//     set, the request waits, the function runs once however many requests are waiting
//     (single-flight), and each waiting request is re-sent once with the interceptors re-applied
//     (so the new token is read). A request is retried at most once; a second 401, a refused
//     refresh (`done(false)`) or a cancelled request delivers the 401 response unchanged, or
//     `cancelled` for a cancelled one.
//
// Every delivery to the caller is on the thread that drains the completion queue, and a refresh
// completion is posted there too, so `done` may be called from anywhere, inline included. A
// destroyed wrapper drops late completions. The refresh function runs on the UI thread and must not
// block: it starts its own request (through the inner service, not this one) and calls `done`
// later. `send` applies the request interceptors only; the refresh is a `submit`-path feature
// (the data layer uses `submit`).
#pragma once

#include "tessera/appfw/http_service.hpp"
#include "tessera/appfw/net_types.hpp"
#include "tessera/runtime/async.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace tessera::appfw {

namespace detail {
class InterceptCore;
} // namespace detail

struct InterceptorConfig {
    using RequestInterceptor = std::function<void(NetRequest&)>;
    using RefreshDone = std::function<void(bool refreshed)>;
    using RefreshFn = std::function<void(RefreshDone done)>;

    std::vector<RequestInterceptor> request;
    RefreshFn refresh;
    int refresh_status = 401;
};

struct InterceptStats {
    std::uint64_t refreshes_started = 0;
    std::uint64_t retries = 0;
    std::uint64_t refresh_failures = 0;
    std::size_t waiting = 0;
};

class InterceptedHttpService final : public HttpService {
public:
    // `inner` and `completions` are borrowed and must outlive the wrapper.
    InterceptedHttpService(HttpService& inner, runtime::CompletionQueue& completions,
                           InterceptorConfig config);
    ~InterceptedHttpService() override;

    InterceptedHttpService(const InterceptedHttpService&) = delete;
    InterceptedHttpService& operator=(const InterceptedHttpService&) = delete;

    [[nodiscard]] runtime::Task<NetResult> send(NetRequest request,
                                                runtime::CancellationToken token) override;
    [[nodiscard]] std::expected<NetTicket, NetError>
    submit(NetRequest request, runtime::CancellationToken token, Callback on_done) override;
    bool cancel(NetTicket ticket) override;

    [[nodiscard]] InterceptStats stats() const;

private:
    HttpService* inner_;
    std::shared_ptr<detail::InterceptCore> core_;
};

} // namespace tessera::appfw
