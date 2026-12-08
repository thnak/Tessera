// SPDX-License-Identifier: MIT

#include "tessera/appfw/http_interceptors.hpp"

#include <algorithm>
#include <optional>
#include <utility>

namespace tessera::appfw {
namespace detail {

struct Flight {
    std::uint64_t id = 0;
    // The request before interceptors, kept only when a refresh is configured, so a retry
    // re-applies them with the new token.
    NetRequest original;
    runtime::CancellationToken token;
    HttpService::Callback on_done;
    NetTicket inner_ticket;
    bool retried = false;
    bool waiting = false;
    std::optional<NetResult> held; // the 401 delivered if the refresh fails
};

class InterceptCore : public std::enable_shared_from_this<InterceptCore> {
public:
    InterceptCore(HttpService& inner, runtime::CompletionQueue& completions,
                  InterceptorConfig config)
        : inner_(&inner),
          completions_(&completions),
          config_(std::move(config)) {}

    void apply(NetRequest& request) const {
        for (const auto& interceptor : config_.request) {
            interceptor(request);
        }
    }

    std::expected<NetTicket, NetError> submit(NetRequest request, runtime::CancellationToken token,
                                              HttpService::Callback on_done) {
        auto flight = std::make_unique<Flight>();
        flight->id = next_id_++;
        flight->token = token;
        flight->on_done = std::move(on_done);
        if (config_.refresh) {
            flight->original = request;
        }
        apply(request);
        const std::uint64_t id = flight->id;
        flights_.push_back(std::move(flight));
        auto inner = send_inner(id, std::move(request));
        if (!inner.has_value()) {
            erase(id);
            return std::unexpected(inner.error());
        }
        return NetTicket{id};
    }

    bool cancel(NetTicket ticket) {
        Flight* flight = find(ticket.value);
        if (flight == nullptr) {
            return false;
        }
        if (!flight->waiting) {
            return inner_->cancel(flight->inner_ticket);
        }
        // Waiting for a refresh: nothing is in flight underneath, so resolve it here, on the queue.
        std::erase(waiters_, ticket.value);
        auto callback = std::move(flight->on_done);
        erase(ticket.value);
        post_delivery(std::move(callback),
                      NetResult(std::unexpected(NetError{NetErrorKind::Cancelled, "cancelled"})));
        return true;
    }

    InterceptStats stats() const {
        InterceptStats out = stats_;
        out.waiting = waiters_.size();
        return out;
    }

private:
    Flight* find(std::uint64_t id) {
        const auto it = std::ranges::find_if(flights_, [id](const auto& f) { return f->id == id; });
        return it == flights_.end() ? nullptr : it->get();
    }
    void erase(std::uint64_t id) {
        std::erase_if(flights_, [id](const auto& f) { return f->id == id; });
    }

    std::expected<NetTicket, NetError> send_inner(std::uint64_t id, NetRequest request) {
        Flight* flight = find(id);
        auto inner = inner_->submit(std::move(request), flight->token,
                                    [weak = weak_from_this(), id](NetResult result) {
                                        if (auto self = weak.lock()) {
                                            self->on_result(id, std::move(result));
                                        }
                                    });
        if (inner.has_value()) {
            if (Flight* current = find(id); current != nullptr) {
                current->inner_ticket = *inner;
            }
        }
        return inner;
    }

    void post_delivery(HttpService::Callback callback, NetResult result) {
        if (!callback) {
            return;
        }
        // A posted lambda must be copyable; the result moves in through a shared holder.
        auto holder = std::make_shared<NetResult>(std::move(result));
        auto cb = std::make_shared<HttpService::Callback>(std::move(callback));
        completions_->post(runtime::CompletionPriority::Visible,
                           [weak = weak_from_this(), holder, cb]() {
                               if (weak.lock()) {
                                   (*cb)(std::move(*holder));
                               }
                           });
    }

    void deliver(std::uint64_t id, NetResult result) {
        Flight* flight = find(id);
        if (flight == nullptr) {
            return;
        }
        auto callback = std::move(flight->on_done);
        erase(id);
        if (callback) {
            callback(std::move(result));
        }
    }

    void on_result(std::uint64_t id, NetResult result) {
        Flight* flight = find(id);
        if (flight == nullptr) {
            return;
        }
        const bool needs_refresh = config_.refresh && result.has_value() &&
                                   result->status == config_.refresh_status && !flight->retried &&
                                   !flight->token.cancelled();
        if (!needs_refresh) {
            deliver(id, std::move(result));
            return;
        }
        flight->retried = true;
        flight->waiting = true;
        flight->held = std::move(result);
        waiters_.push_back(id);
        if (refreshing_) {
            return;
        }
        refreshing_ = true;
        ++stats_.refreshes_started;
        config_.refresh([weak = weak_from_this(), completions = completions_](bool refreshed) {
            // Always through the queue, so an inline `done` cannot re-enter `on_result`.
            completions->post(runtime::CompletionPriority::Visible, [weak, refreshed]() {
                if (auto self = weak.lock()) {
                    self->finish_refresh(refreshed);
                }
            });
        });
    }

    void finish_refresh(bool refreshed) {
        refreshing_ = false;
        if (!refreshed) {
            ++stats_.refresh_failures;
        }
        std::vector<std::uint64_t> waiting;
        waiting.swap(waiters_);
        for (const std::uint64_t id : waiting) {
            Flight* flight = find(id);
            if (flight == nullptr) {
                continue;
            }
            flight->waiting = false;
            if (!refreshed) {
                deliver(id, std::move(*flight->held));
                continue;
            }
            if (flight->token.cancelled()) {
                deliver(id,
                        NetResult(std::unexpected(NetError{NetErrorKind::Cancelled, "cancelled"})));
                continue;
            }
            ++stats_.retries;
            NetRequest request = flight->original;
            apply(request);
            auto inner = send_inner(id, std::move(request));
            if (!inner.has_value()) {
                deliver(id, std::unexpected(inner.error()));
            }
        }
    }

    HttpService* inner_;
    runtime::CompletionQueue* completions_;
    InterceptorConfig config_;
    std::vector<std::unique_ptr<Flight>> flights_;
    std::vector<std::uint64_t> waiters_;
    std::uint64_t next_id_ = 1;
    bool refreshing_ = false;
    InterceptStats stats_;
};

} // namespace detail

InterceptedHttpService::InterceptedHttpService(HttpService& inner,
                                               runtime::CompletionQueue& completions,
                                               InterceptorConfig config)
    : inner_(&inner),
      core_(std::make_shared<detail::InterceptCore>(inner, completions, std::move(config))) {}

InterceptedHttpService::~InterceptedHttpService() = default;

runtime::Task<NetResult> InterceptedHttpService::send(NetRequest request,
                                                      runtime::CancellationToken token) {
    core_->apply(request);
    return inner_->send(std::move(request), std::move(token));
}

std::expected<NetTicket, NetError> InterceptedHttpService::submit(NetRequest request,
                                                                  runtime::CancellationToken token,
                                                                  Callback on_done) {
    return core_->submit(std::move(request), std::move(token), std::move(on_done));
}

bool InterceptedHttpService::cancel(NetTicket ticket) {
    return core_->cancel(ticket);
}

InterceptStats InterceptedHttpService::stats() const {
    return core_->stats();
}

} // namespace tessera::appfw
