// SPDX-License-Identifier: MIT

#include "tessera/appfw/pipeline_prewarm.hpp"

#include <mutex>
#include <utility>

namespace tessera::appfw {
namespace {

enum class SlotState : std::uint8_t { Empty, Filled, Running, Ready };

} // namespace

struct PipelinePrewarm::State {
    struct Slot {
        Build build;
        std::unique_ptr<rendering::rhi::Pipeline> pipeline;
        SlotState state = SlotState::Empty;
        bool failed = false;
    };

    std::mutex mutex;
    std::unique_ptr<Slot[]> slots;
    std::size_t capacity = 0;
    std::size_t queued = 0;
    std::size_t running = 0;
    std::size_t ready = 0;
    std::size_t completed = 0;
    std::size_t failed = 0;
    std::size_t skipped = 0;
    std::size_t refused = 0;
    bool cancelled = false;
};

PipelinePrewarm::PipelinePrewarm(runtime::IoTaskExecutor& executor, std::size_t capacity)
    : state_(std::make_shared<State>()),
      executor_(&executor) {
    state_->capacity = capacity == 0 ? 1 : capacity;
    state_->slots = std::make_unique<State::Slot[]>(state_->capacity);
}

PipelinePrewarm::~PipelinePrewarm() {
    cancel();
}

std::optional<PipelinePrewarm::Token> PipelinePrewarm::add(Build build) {
    if (!build || started_) {
        return std::nullopt;
    }
    const std::lock_guard<std::mutex> lock(state_->mutex);
    if (state_->cancelled) {
        return std::nullopt;
    }
    for (std::size_t index = 0; index < state_->capacity; ++index) {
        State::Slot& slot = state_->slots[index];
        if (slot.state != SlotState::Empty) {
            continue;
        }
        slot.build = std::move(build);
        slot.pipeline.reset();
        slot.failed = false;
        slot.state = SlotState::Filled;
        ++state_->queued;
        return static_cast<Token>(index);
    }
    return std::nullopt;
}

bool PipelinePrewarm::start_after_first_frame() {
    if (started_) {
        return false;
    }
    {
        const std::lock_guard<std::mutex> lock(state_->mutex);
        if (state_->cancelled) {
            return false;
        }
    }
    started_ = true;
    post_next();
    return true;
}

void PipelinePrewarm::post_next() {
    if (!started_) {
        return;
    }
    std::size_t index = 0;
    {
        const std::lock_guard<std::mutex> lock(state_->mutex);
        if (state_->cancelled || state_->running != 0 || state_->queued == 0) {
            return;
        }
        for (; index < state_->capacity; ++index) {
            if (state_->slots[index].state == SlotState::Filled) {
                break;
            }
        }
        if (index == state_->capacity) {
            return;
        }
        state_->slots[index].state = SlotState::Running;
        --state_->queued;
        ++state_->running;
    }
    std::shared_ptr<State> state = state_;
    std::function<void()> completion;
    if (on_built_) {
        completion = [state, on_built = on_built_] {
            {
                const std::lock_guard<std::mutex> lock(state->mutex);
                if (state->cancelled) {
                    return; // the owner of the callback may be gone
                }
            }
            on_built();
        };
    }
    const bool posted = executor_->post(
        runtime::IoTask{[state, index] {
                            Build build;
                            {
                                const std::lock_guard<std::mutex> lock(state->mutex);
                                State::Slot& slot = state->slots[index];
                                build = std::move(slot.build);
                                // A cancel that arrived after the post still lets this body skip
                                // the driver call.
                                if (state->cancelled) {
                                    slot.state = SlotState::Empty;
                                    --state->running;
                                    return;
                                }
                            }
                            std::unique_ptr<rendering::rhi::Pipeline> pipeline;
                            bool threw = false;
                            try {
                                pipeline = build ? build() : nullptr;
                            } catch (...) {
                                // A refused optional pipeline is expected (a capability the device
                                // lacks); the queue continues with the next build (ADR-025
                                // boundary).
                                threw = true;
                            }
                            const std::lock_guard<std::mutex> lock(state->mutex);
                            State::Slot& slot = state->slots[index];
                            --state->running;
                            if (state->cancelled) {
                                // Own result released; the count is what teardown reports as
                                // discarded work.
                                slot.state = SlotState::Empty;
                                return;
                            }
                            slot.pipeline = std::move(pipeline);
                            slot.failed = threw;
                            slot.state = SlotState::Ready;
                            ++state->ready;
                        },
                        std::move(completion), runtime::IoLane::Background});
    if (!posted) {
        const std::lock_guard<std::mutex> lock(state_->mutex);
        State::Slot& slot = state_->slots[index];
        // The build was already moved out by the body only if it ran; a refused post never ran it,
        // so the callable is still here and the slot can be retried on the next frame.
        slot.state = SlotState::Filled;
        --state_->running;
        ++state_->queued;
        ++state_->refused;
    }
}

std::size_t PipelinePrewarm::collect(std::span<Built> out) {
    std::size_t written = 0;
    {
        const std::lock_guard<std::mutex> lock(state_->mutex);
        if (state_->cancelled) {
            return 0;
        }
        for (std::size_t index = 0; index < state_->capacity && written < out.size(); ++index) {
            State::Slot& slot = state_->slots[index];
            if (slot.state != SlotState::Ready) {
                continue;
            }
            Built& built = out[written++];
            built.token = static_cast<Token>(index);
            built.pipeline = std::move(slot.pipeline);
            built.failed = slot.failed;
            slot.failed = false;
            slot.state = SlotState::Empty;
            --state_->ready;
            if (built.pipeline != nullptr) {
                ++state_->completed;
            } else if (built.failed) {
                ++state_->failed;
            } else {
                ++state_->skipped;
            }
        }
    }
    // Posting happens outside the result lock (the executor may call back into this object only on
    // the UI thread, but holding the lock across a post is needless contention).
    post_next();
    return written;
}

std::size_t PipelinePrewarm::pending() const noexcept {
    const std::lock_guard<std::mutex> lock(state_->mutex);
    if (state_->cancelled) {
        return 0;
    }
    return state_->queued + state_->running + state_->ready;
}

bool PipelinePrewarm::busy() const noexcept {
    const std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->running != 0;
}

std::size_t PipelinePrewarm::completed() const noexcept {
    const std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->completed;
}

std::size_t PipelinePrewarm::failed() const noexcept {
    const std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->failed;
}

std::size_t PipelinePrewarm::skipped() const noexcept {
    const std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->skipped;
}

std::size_t PipelinePrewarm::refused() const noexcept {
    const std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->refused;
}

void PipelinePrewarm::cancel() noexcept {
    started_ = false;
    const std::lock_guard<std::mutex> lock(state_->mutex);
    state_->cancelled = true;
    for (std::size_t index = 0; index < state_->capacity; ++index) {
        State::Slot& slot = state_->slots[index];
        if (slot.state == SlotState::Filled) {
            slot.build = Build{};
            --state_->queued;
        } else if (slot.state == SlotState::Ready) {
            slot.pipeline.reset();
            --state_->ready;
        }
        if (slot.state != SlotState::Running) {
            slot.state = SlotState::Empty;
        }
    }
}

} // namespace tessera::appfw
