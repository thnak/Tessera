// SPDX-License-Identifier: MIT

#include "tessera/appfw/query_mutation.hpp"

#include <string>
#include <utility>

namespace tessera::appfw {
namespace detail {

struct MutationCore {
    HttpService* http = nullptr;
    MutationSpec spec;
    std::function<void(const QueryMatcher&)> invalidate;
    MutationState state;
    std::uint64_t epoch = 0;
    NetTicket ticket;
    runtime::CancellationSource source;
    bool alive = true;

    // Stops the pending call, if any. The epoch bump is what discards a result already in flight.
    void cancel_pending() {
        ++epoch;
        source.cancel();
        if (ticket) {
            http->cancel(ticket);
        }
        ticket = {};
    }

    void finish(NetResult result) {
        ticket = {};
        if (!result.has_value()) {
            if (result.error().kind == NetErrorKind::Cancelled) {
                state.status = MutationStatus::Idle;
                return;
            }
            fail(runtime::DataError{std::string(net_error_kind_name(result.error().kind)),
                                    result.error().message},
                 0);
            return;
        }
        const NetResponse& response = *result;
        state.http_status = response.status;
        if (response.status < 200 || response.status >= 300) {
            fail(runtime::DataError{"http_" + std::to_string(response.status),
                                    "HTTP " + std::to_string(response.status)},
                 response.status);
            return;
        }
        state.status = MutationStatus::Success;
        state.error.reset();
        ++state.completed;
        // Callbacks may call back into the mutation; the state is already final.
        if (spec.on_success) {
            spec.on_success(response);
        }
        if (invalidate) {
            for (const QueryMatcher& matcher : spec.invalidates) {
                invalidate(matcher);
            }
        }
    }

    void fail(runtime::DataError error, int http_status) {
        state.status = MutationStatus::Error;
        state.http_status = http_status;
        state.error = std::move(error);
        ++state.completed;
        if (spec.on_error) {
            spec.on_error(*state.error);
        }
    }
};

} // namespace detail

Mutation::Mutation(HttpService& http, MutationSpec spec,
                   std::function<void(const QueryMatcher&)> invalidate)
    : core_(std::make_shared<detail::MutationCore>()) {
    core_->http = &http;
    core_->spec = std::move(spec);
    core_->invalidate = std::move(invalidate);
}

Mutation::~Mutation() {
    if (core_ != nullptr) {
        // No callback after the owner is gone: a late result sees `alive == false` and is dropped.
        core_->alive = false;
        core_->cancel_pending();
    }
}

Mutation::Mutation(Mutation&&) noexcept = default;

Mutation& Mutation::operator=(Mutation&& other) noexcept {
    if (this != &other) {
        if (core_ != nullptr) {
            core_->alive = false;
            core_->cancel_pending();
        }
        core_ = std::move(other.core_);
    }
    return *this;
}

bool Mutation::mutate(NetRequest request) {
    if (core_ == nullptr || core_->state.pending()) {
        return false;
    }
    detail::MutationCore& core = *core_;
    core.source = runtime::CancellationSource();
    const std::uint64_t epoch = ++core.epoch;
    core.state.status = MutationStatus::Pending;
    core.state.error.reset();
    core.state.http_status = 0;
    auto submitted = core.http->submit(std::move(request), core.source.token(),
                                       [core_ptr = core_, epoch](NetResult result) {
                                           if (!core_ptr->alive || core_ptr->epoch != epoch) {
                                               return;
                                           }
                                           core_ptr->finish(std::move(result));
                                       });
    if (!submitted.has_value()) {
        core.fail(runtime::DataError{std::string(net_error_kind_name(submitted.error().kind)),
                                     submitted.error().message},
                  0);
        return false;
    }
    core.ticket = *submitted;
    return true;
}

void Mutation::reset() {
    if (core_ == nullptr) {
        return;
    }
    core_->cancel_pending();
    const std::uint64_t completed = core_->state.completed;
    core_->state = MutationState{};
    core_->state.completed = completed;
}

const MutationState& Mutation::state() const noexcept {
    static const MutationState kEmpty;
    return core_ != nullptr ? core_->state : kEmpty;
}

} // namespace tessera::appfw
