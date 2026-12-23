// SPDX-License-Identifier: MIT

#include "tessera/appfw/fetch_host.hpp"

#include <array>
#include <charconv>
#include <coroutine>
#include <memory>
#include <optional>
#include <utility>

namespace tessera::appfw {
namespace {

// Shared by the completion callback and the suspended run; both run on the drain thread.
struct FetchWait {
    std::optional<NetResult> result;
    runtime::detail::TaskStateBase* waiter = nullptr;
};

// Suspends the run until the submitted request resolves or the run is cancelled. Destroying the
// frame first (cancellation, scope shutdown) cancels the request, and a late completion then finds
// no waiter.
class FetchAwaiter {
public:
    FetchAwaiter(HttpService& http, NetRequest request, runtime::CancellationToken token)
        : http_(http),
          request_(std::move(request)),
          token_(std::move(token)) {}

    FetchAwaiter(const FetchAwaiter&) = delete;
    FetchAwaiter& operator=(const FetchAwaiter&) = delete;

    ~FetchAwaiter() {
        wait_->waiter = nullptr;
        if (ticket_ && !wait_->result) {
            (void)http_.cancel(ticket_);
        }
    }

    [[nodiscard]] bool await_ready() const noexcept {
        return false;
    }

    template<typename ParentPromise>
    bool await_suspend(std::coroutine_handle<ParentPromise> parent) {
        const std::shared_ptr<runtime::detail::TaskStateBase> state =
            parent.promise().self_.lock();
        if (state == nullptr) {
            throw std::logic_error("task awaited outside a Tessera task coroutine");
        }
        state->arm_cancel_wakeup();
        wait_->waiter = state.get();
        const auto submitted = http_.submit(std::move(request_), token_,
                                            [wait = wait_](NetResult result) {
                                                wait->result.emplace(std::move(result));
                                                if (wait->waiter != nullptr) {
                                                    wait->waiter->post_resume();
                                                }
                                            });
        if (!submitted) {
            wait_->result.emplace(std::unexpected(submitted.error()));
            return false;
        }
        ticket_ = *submitted;
        return true;
    }

    [[nodiscard]] NetResult await_resume() {
        wait_->waiter = nullptr;
        if (!wait_->result) {
            // Woken by cancellation before the completion; the destructor cancels the request.
            return std::unexpected(NetError{NetErrorKind::Cancelled, "cancelled", 0});
        }
        return std::move(*wait_->result);
    }

private:
    HttpService& http_;
    NetRequest request_;
    runtime::CancellationToken token_;
    NetTicket ticket_{};
    std::shared_ptr<FetchWait> wait_ = std::make_shared<FetchWait>();
};

bool unreserved(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
           c == '_' || c == '.' || c == '~';
}

} // namespace

runtime::Task<NetResponse> FetchHost::fetch(runtime::TaskContext context, NetRequest request) {
    NetResult result = co_await FetchAwaiter(*http_, std::move(request), context.token);
    if (!result) {
        if (result.error().kind == NetErrorKind::Cancelled) {
            throw runtime::TaskCancelled();
        }
        throw FetchError(std::string(net_error_kind_name(result.error().kind)) + ": " +
                         result.error().message);
    }
    co_return std::move(*result);
}

std::string url_part(std::string_view value) {
    if (value == "." || value == "..") {
        throw FetchError("bad_url: a URL part cannot be `.` or `..`");
    }
    constexpr std::string_view kHex = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size());
    for (const char c : value) {
        if (unreserved(c)) {
            out.push_back(c);
        } else {
            const auto byte = static_cast<unsigned char>(c);
            out.push_back('%');
            out.push_back(kHex[byte >> 4U]);
            out.push_back(kHex[byte & 15U]);
        }
    }
    return out;
}

std::string url_part(double value) {
    std::array<char, 32> buffer{};
    const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    return std::string(buffer.data(), written.ptr);
}

} // namespace tessera::appfw
