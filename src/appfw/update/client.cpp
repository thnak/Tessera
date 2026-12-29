// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/client.hpp"

#include <atomic>
#include <optional>
#include <utility>

namespace tessera::appfw::update {

struct UpdateClient::State {
    std::shared_ptr<UpdateEngine> engine;
    runtime::CancellationSource cancellation;
    ClientPhase phase = ClientPhase::Idle;
    std::optional<Offer> offer;
    bool busy = false;
    bool gone = false;
    std::atomic<std::uint64_t> done{0};
    std::atomic<std::uint64_t> total{0};

    void move_to(ClientPhase next) {
        if (can_transition(phase, next)) {
            phase = next;
        }
    }
};

UpdateClient::UpdateClient(std::shared_ptr<UpdateEngine> engine, runtime::IoTaskExecutor& executor)
    : state_(std::make_shared<State>()),
      executor_(executor) {
    state_->engine = std::move(engine);
}

UpdateClient::~UpdateClient() {
    state_->gone = true;
    state_->cancellation.cancel();
}

bool UpdateClient::check(CheckCallback done) {
    State& now = *state_;
    if (now.busy || (now.phase != ClientPhase::Idle && now.phase != ClientPhase::UpToDate &&
                     now.phase != ClientPhase::Available)) {
        return false;
    }
    now.cancellation = runtime::CancellationSource{};
    auto result = std::make_shared<std::optional<std::expected<CheckResult, UpdateError>>>();
    runtime::IoTask task;
    task.lane = runtime::IoLane::Background;
    task.work = [state = state_, result, token = now.cancellation.token()] {
        *result = state->engine->check(token);
    };
    task.completion = [state = state_, result, done = std::move(done)] {
        state->busy = false;
        if (state->gone || !*result) {
            return;
        }
        auto& answer = **result;
        state->offer = answer ? answer->offer : std::nullopt;
        state->move_to(!answer         ? ClientPhase::Idle
                       : answer->offer ? ClientPhase::Available
                                       : ClientPhase::UpToDate);
        if (done) {
            done(std::move(answer));
        }
    };
    if (!executor_.post(std::move(task))) {
        return false;
    }
    now.busy = true;
    now.phase = ClientPhase::Checking;
    return true;
}

bool UpdateClient::download(StageCallback done) {
    State& now = *state_;
    if (now.busy || now.phase != ClientPhase::Available || !now.offer) {
        return false;
    }
    now.cancellation = runtime::CancellationSource{};
    now.done = 0;
    now.total = 0;
    auto result = std::make_shared<std::optional<std::expected<void, UpdateError>>>();
    runtime::IoTask task;
    task.lane = runtime::IoLane::Background;
    task.work = [state = state_, result, offer = *now.offer, token = now.cancellation.token()] {
        State* raw = state.get();
        *result = raw->engine->stage(offer, token, [raw](std::uint64_t got, std::uint64_t all) {
            raw->total.store(all, std::memory_order_relaxed);
            raw->done.store(got, std::memory_order_relaxed);
        });
    };
    task.completion = [state = state_, result, done = std::move(done)] {
        state->busy = false;
        if (state->gone || !*result) {
            return;
        }
        if (**result) {
            state->move_to(ClientPhase::Verifying);
            state->move_to(ClientPhase::Staged);
        } else {
            state->move_to(ClientPhase::Idle);
        }
        if (done) {
            done(std::move(**result));
        }
    };
    if (!executor_.post(std::move(task))) {
        return false;
    }
    now.busy = true;
    now.phase = ClientPhase::Downloading;
    return true;
}

void UpdateClient::cancel() {
    state_->cancellation.cancel();
}

ClientPhase UpdateClient::phase() const noexcept {
    return state_->phase;
}

DownloadProgress UpdateClient::progress() const noexcept {
    return {state_->done.load(std::memory_order_relaxed),
            state_->total.load(std::memory_order_relaxed)};
}

} // namespace tessera::appfw::update
