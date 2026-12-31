// SPDX-License-Identifier: MIT
//
// `FetchHost`: what the TSX `fetch` shim (ADR-075 section 2) runs on. A component that calls
// `fetch` requires it (ADR-050 section 3.1), so the composition root provides one over its
// `HttpService` (a `NetClient`, an `InterceptedHttpService`, or a fake in a test) and startup
// validation names a component whose host is missing.
//
// A generated handler or effect `co_await`s `fetch` on its own run context, so the request is
// cancelled with the run (unmount, replaced run, dependency change) and a cancelled run never
// resumes into a setter. The request goes through `HttpService::submit`, so request interceptors
// and the single-flight 401 refresh apply.
//
// Failures are exceptions of the run only, caught by the generated handler and turned into the
// `.catch` text: a transport failure, and a body that does not decode. As in a browser a 4xx/5xx
// response is not a failure by itself; `decode_response` names the status when the body of one does
// not decode. Nothing here blocks, sleeps or retries.

#pragma once

#include "tessera/appfw/http_service.hpp"
#include "tessera/appfw/json_decode.hpp"
#include "tessera/appfw/service_id.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/runtime/task.hpp"
#include "tessera/runtime/task_context.hpp"

#include <concepts>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace tessera::appfw {

class FetchError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class FetchHost {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.fetch");

    // `http` is borrowed and must outlive the host and every run that fetches through it.
    explicit FetchHost(HttpService& http) noexcept
        : http_(&http) {}

    FetchHost(const FetchHost&) = delete;
    FetchHost& operator=(const FetchHost&) = delete;

    // Resumes with the response on the thread that drains the completion queue. Throws
    // `FetchError` (the `NetError` kind and message) for a refused or failed request, and
    // `runtime::TaskCancelled` when the run was cancelled, which also cancels the request.
    [[nodiscard]] runtime::Task<NetResponse> fetch(runtime::TaskContext context,
                                                   NetRequest request);

private:
    HttpService* http_;
};

// One interpolated part of a URL template, percent-encoded so it can only ever be one value inside
// one path segment or query value. A part that is `.` or `..` would change the path, so it throws.
[[nodiscard]] std::string url_part(std::string_view value);
[[nodiscard]] std::string url_part(double value);
template<std::integral T> [[nodiscard]] std::string url_part(T value) {
    if constexpr (std::same_as<T, bool>) {
        return value ? "true" : "false";
    } else {
        return std::to_string(value);
    }
}

// `r.text()`.
[[nodiscard]] inline std::string response_text(NetResponse response) {
    return std::move(response.body);
}

// `r.json<T>()`.
template<typename T> [[nodiscard]] T decode_response(const NetResponse& response) {
    const std::string status = response.status >= 200 && response.status < 300
                                   ? std::string()
                                   : "http " + std::to_string(response.status) + ": ";
    const auto parsed = tessera::harness::parse_json(response.body);
    if (!parsed) {
        throw FetchError(status + "the response is not JSON");
    }
    T out{};
    DecodeError error;
    if (!tessera_decode(*parsed, out, error)) {
        throw FetchError(status + error.text());
    }
    return out;
}

// A `fetch` member of a `Promise` join (ADR-124): the request and its body read as one child task
// of the run, so the join's cancellation cancels the request.
[[nodiscard]] inline runtime::Task<std::string>
fetch_text(FetchHost& host, runtime::TaskContext context, NetRequest request) {
    co_return response_text(co_await host.fetch(context, std::move(request)));
}

template<typename T>
[[nodiscard]] runtime::Task<T> fetch_json(FetchHost& host, runtime::TaskContext context,
                                          NetRequest request) {
    const NetResponse response = co_await host.fetch(context, std::move(request));
    co_return decode_response<T>(response);
}

} // namespace tessera::appfw
