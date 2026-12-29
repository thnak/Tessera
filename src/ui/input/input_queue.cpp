// SPDX-License-Identifier: MIT

#include "tessera/ui/input.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

namespace tessera::ui {
namespace {

bool same_pointer_move(const InputEvent& previous, const InputEvent& next) {
    // Coalescing is per pointer id and per device kind: events of different kinds are never merged
    // even when a producer reuses an id, so a mouse move cannot absorb a touch contact (or the
    // other way round) and lose the kind that the router branches on.
    // A file drag reports only its position, so consecutive moves coalesce like pointer moves.
    return (previous.type == InputEventType::PointerMove ||
            previous.type == InputEventType::FileDragMove) &&
           next.type == previous.type && previous.pointer_id == next.pointer_id &&
           previous.pointer_kind == next.pointer_kind;
}

} // namespace

InputQueue::InputQueue(std::size_t capacity) {
    if (capacity == 0) {
        throw std::invalid_argument("input queue capacity must be greater than zero");
    }
    capacity_ = capacity;
    buffer_.resize(capacity_ + 1);
}

bool InputQueue::push(const InputEvent& event) {
    const std::size_t tail = producer_.tail.load(std::memory_order_relaxed);
    const std::size_t head = consumer_.head.load(std::memory_order_acquire);
    if (tail - head == capacity_) {
        producer_.overflowed.store(true, std::memory_order_relaxed);
        return false;
    }
    buffer_[tail % buffer_.size()] = event;
    producer_.tail.store(tail + 1, std::memory_order_release);
    return true;
}

bool InputQueue::pop(InputEvent& event) {
    const std::size_t head = consumer_.head.load(std::memory_order_relaxed);
    if (head == producer_.tail.load(std::memory_order_acquire)) {
        return false;
    }
    event = buffer_[head % buffer_.size()];
    consumer_.head.store(head + 1, std::memory_order_release);
    return true;
}

std::uint32_t InputQueue::stage_files(FileList files) {
    if (++last_file_token_ == 0) {
        ++last_file_token_;
    }
    FileSlot& slot = file_slots_[last_file_token_ % kFileSlots];
    slot.token = last_file_token_;
    slot.files = std::move(files);
    return slot.token;
}

FileList InputQueue::take_files(std::uint32_t token) {
    FileSlot& slot = file_slots_[token % kFileSlots];
    if (token == 0 || slot.token != token) {
        return {};
    }
    slot.token = 0;
    return std::exchange(slot.files, {});
}

std::size_t InputQueue::size() const {
    const std::size_t head = consumer_.head.load(std::memory_order_acquire);
    const std::size_t tail = producer_.tail.load(std::memory_order_acquire);
    return tail - head;
}

bool InputQueue::empty() const {
    return size() == 0;
}

InputSampler::InputSampler(std::size_t max_events) {
    if (max_events == 0) {
        throw std::invalid_argument("input sampler max_events must be greater than zero");
    }
    events_.reserve(max_events);
}

void InputSampler::sample(InputQueue& queue) {
    sample(queue, std::numeric_limits<std::size_t>::max());
}

void InputSampler::sample(InputQueue& queue, std::size_t max_events) {
    events_.clear();
    if (max_events == 0) {
        return;
    }

    InputEvent event;
    std::size_t popped = 0;
    while (popped < max_events && queue.pop(event)) {
        ++popped;
        if (!events_.empty() && same_pointer_move(events_.back(), event)) {
            InputEvent& previous = events_.back();
            previous.timestamp_s = event.timestamp_s;
            previous.x = event.x;
            previous.y = event.y;
            previous.dx += event.dx;
            previous.dy += event.dy;
            previous.pressure = event.pressure;
            previous.modifiers = event.modifiers;
            previous.is_primary = event.is_primary;
            continue;
        }
        events_.push_back(event);
    }
}

} // namespace tessera::ui
