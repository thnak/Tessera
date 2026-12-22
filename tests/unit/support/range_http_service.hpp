// SPDX-License-Identifier: MIT
//
// An `HttpService` that serves one file from memory with `Range` support, for the progressive media
// tests (issue #1303). It answers from `answer_all()`, on the thread the test calls it on, and can
// be told to misbehave.

#pragma once

#include "tessera/appfw/http_service.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::net_test {

class RangeHttpService final : public appfw::HttpService {
public:
    explicit RangeHttpService(std::string file)
        : file_(std::move(file)) {}

    // --- what the server does ------------------------------------------------------------------
    std::string etag = "\"one\"";
    bool supports_ranges = true;
    int status = 0;            // answer everything with this instead
    std::size_t fail_next = 0; // requests to end as a timeout
    bool wrong_range = false;  // answer with the bytes after the asked ones
    void replace_file(std::string file) {
        file_ = std::move(file);
        etag = "\"two\"";
    }

    // --- what it saw ---------------------------------------------------------------------------
    std::vector<appfw::NetRequest> requests;

    // Answers every request submitted so far; returns how many.
    std::size_t answer_all() {
        std::deque<Pending> pending = std::exchange(pending_, {});
        for (Pending& one : pending) {
            one.on_done(one.token.cancelled() ? std::unexpected(appfw::NetError{
                                                    appfw::NetErrorKind::Cancelled, {}, 0})
                                              : answer(one.request));
        }
        return pending.size();
    }
    [[nodiscard]] std::size_t waiting() const noexcept {
        return pending_.size();
    }

    // --- HttpService ---------------------------------------------------------------------------
    [[nodiscard]] runtime::Task<appfw::NetResult> send(appfw::NetRequest,
                                                       runtime::CancellationToken) override {
        return {};
    }
    [[nodiscard]] std::expected<appfw::NetTicket, appfw::NetError>
    submit(appfw::NetRequest request, runtime::CancellationToken token, Callback on_done) override {
        requests.push_back(request);
        pending_.push_back(Pending{std::move(request), std::move(token), std::move(on_done)});
        return appfw::NetTicket{requests.size()};
    }
    bool cancel(appfw::NetTicket) override {
        return false;
    }

private:
    struct Pending {
        appfw::NetRequest request;
        runtime::CancellationToken token;
        Callback on_done;
    };

    [[nodiscard]] appfw::NetResult answer(const appfw::NetRequest& request) {
        if (fail_next > 0) {
            --fail_next;
            return std::unexpected(appfw::NetError{appfw::NetErrorKind::Timeout, "slow", 0});
        }
        appfw::NetResponse response;
        response.headers = {{"content-type", "video/mp4"}, {"etag", etag}};
        if (status != 0) {
            response.status = status;
            return response;
        }
        const std::string* const range = appfw::find_header(request.headers, "Range");
        const std::string* const same = appfw::find_header(request.headers, "If-Range");
        if (!supports_ranges || range == nullptr || (same != nullptr && *same != etag)) {
            response.status = 200;
            response.body = file_;
            return response;
        }
        std::size_t first = 0;
        std::size_t last = 0;
        const char* const end = range->data() + range->size();
        const char* const dash = std::from_chars(range->data() + 6, end, first).ptr;
        (void)std::from_chars(dash + 1, end, last);
        first += wrong_range ? 1 : 0;
        last = std::min(last, file_.size() - 1);
        response.status = 206;
        response.headers.emplace_back("Content-Range", "bytes " + std::to_string(first) + "-" +
                                                           std::to_string(last) + "/" +
                                                           std::to_string(file_.size()));
        response.body = file_.substr(first, last - first + 1);
        return response;
    }

    std::string file_;
    std::deque<Pending> pending_;
};

} // namespace tessera::net_test
