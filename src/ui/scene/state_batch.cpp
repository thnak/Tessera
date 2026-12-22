// SPDX-License-Identifier: MIT

#include "tessera/ui/scene/state_batch.hpp"

#include <algorithm>
#include <cstring>
#include <exception>
#include <functional>
#include <vector>

namespace tessera::ui {
namespace {

struct PendingWrite {
    void* cell; // null once forgotten
    void* value;
    detail::StateCommit commit;
    std::uint64_t* dirty;
    std::uint64_t* bits;
    std::uint32_t words;
};

struct Hook {
    void* context; // null once forgotten or run
    StateHook run;
};

// Bump storage with stable addresses. The first block is kept for the next batch, so a repeated
// batch of ordinary size allocates nothing; a larger one gives its extra blocks back.
class Arena {
public:
    void* take(std::size_t size, std::size_t align) {
        if (!blocks_.empty()) {
            if (void* const place = fit(size, align)) {
                return place;
            }
        }
        blocks_.reserve(blocks_.size() + 1);
        const std::size_t bytes = std::max(kBlock, size + align);
        blocks_.push_back({std::make_unique_for_overwrite<std::byte[]>(bytes), bytes});
        used_ = 0;
        return fit(size, align);
    }

    void reset() noexcept {
        if (blocks_.size() > 1) {
            blocks_.resize(1);
        }
        used_ = 0;
    }

private:
    static constexpr std::size_t kBlock = 1024;

    struct Block {
        std::unique_ptr<std::byte[]> data;
        std::size_t bytes = 0;
    };

    void* fit(std::size_t size, std::size_t align) noexcept {
        Block& block = blocks_.back();
        void* place = block.data.get() + used_;
        std::size_t left = block.bytes - used_;
        if (std::align(align, size, place, left) == nullptr) {
            return nullptr;
        }
        used_ = block.bytes - left + size;
        return place;
    }

    std::vector<Block> blocks_;
    std::size_t used_ = 0;
};

struct Batch {
    int depth = 0;
    bool draining = false;
    std::vector<PendingWrite> writes;
    std::vector<Hook> hooks;
    Arena arena;

    ~Batch() {
        drop();
    }

    void commit() noexcept {
        for (PendingWrite& write : writes) {
            write.commit(write.cell, write.value);
            for (std::uint32_t i = 0; write.cell != nullptr && i < write.words; ++i) {
                write.dirty[i] |= write.bits[i];
            }
        }
        writes.clear();
        arena.reset();
    }

    void drop() noexcept {
        for (PendingWrite& write : writes) {
            write.commit(nullptr, write.value);
        }
        writes.clear();
    }

    // Hooks may open batches of their own; the hooks those add join this pass, so a chain of
    // effects never recurses.
    void drain() {
        struct Reset {
            Batch& batch;
            ~Reset() {
                batch.hooks.clear();
                batch.draining = false;
            }
        } reset{*this};
        draining = true;
        for (std::size_t i = 0; i < hooks.size(); ++i) {
            const Hook hook = std::exchange(hooks[i], Hook{nullptr, nullptr});
            if (hook.run != nullptr) {
                hook.run(hook.context);
            }
        }
    }
};

Batch& batch() noexcept {
    thread_local Batch instance;
    return instance;
}

} // namespace

StateBatch::StateBatch() noexcept
    : exceptions_(std::uncaught_exceptions()) {
    ++batch().depth;
}

StateBatch::~StateBatch() noexcept(false) {
    Batch& open = batch();
    if (open.depth > 1) {
        --open.depth;
        return;
    }
    open.commit();
    open.depth = 0;
    if (open.draining || open.hooks.empty()) {
        return;
    }
    if (std::uncaught_exceptions() > exceptions_) {
        open.hooks.clear();
        return;
    }
    open.drain();
}

bool state_batch_open() noexcept {
    return batch().depth > 0;
}

void after_commit(void* context, StateHook hook) {
    Batch& open = batch();
    if (open.depth == 0) {
        hook(context);
        return;
    }
    for (const Hook& waiting : open.hooks) {
        if (waiting.context == context && waiting.run == hook) {
            return;
        }
    }
    open.hooks.push_back({context, hook});
}

void forget_state(const void* begin, std::size_t bytes) noexcept {
    Batch& open = batch();
    if (open.writes.empty() && open.hooks.empty()) {
        return;
    }
    const auto* const first = static_cast<const std::byte*>(begin);
    const auto inside = [first, last = first + bytes](const void* address) {
        const auto* const at = static_cast<const std::byte*>(address);
        return !std::less<>{}(at, first) && std::less<>{}(at, last);
    };
    for (PendingWrite& write : open.writes) {
        if (write.cell != nullptr && inside(write.cell)) {
            write.cell = nullptr;
        }
    }
    for (Hook& hook : open.hooks) {
        if (hook.context != nullptr && inside(hook.context)) {
            hook = Hook{nullptr, nullptr};
        }
    }
}

namespace detail {

void* find_pending(const void* cell) noexcept {
    for (const PendingWrite& write : batch().writes) {
        if (write.cell == cell) {
            return write.value;
        }
    }
    return nullptr;
}

PendingSlot pending_slot(void* cell, std::size_t size, std::size_t align, StateCommit commit,
                         std::span<std::uint64_t> dirty) {
    Batch& open = batch();
    for (const PendingWrite& write : open.writes) {
        if (write.cell == cell) {
            return {write.value, write.bits, false};
        }
    }
    auto* const bits =
        static_cast<std::uint64_t*>(open.arena.take(dirty.size_bytes(), alignof(std::uint64_t)));
    std::ranges::fill_n(bits, static_cast<std::ptrdiff_t>(dirty.size()), std::uint64_t{0});
    void* const value = open.arena.take(size, align);
    open.writes.push_back(
        {cell, value, commit, dirty.data(), bits, static_cast<std::uint32_t>(dirty.size())});
    return {value, bits, true};
}

namespace {

template<std::size_t Size> void commit_scalar(void* cell, void* value) noexcept {
    if (cell != nullptr) {
        std::memcpy(cell, value, Size);
    }
}

// Writes the value and returns the words its dirty bits go to.
std::uint64_t* write_scalar(void* cell, const void* value, std::size_t size,
                            std::span<std::uint64_t> dirty) {
    if (!state_batch_open()) {
        std::memcpy(cell, value, size);
        return dirty.data();
    }
    const StateCommit commit = size == 1   ? &commit_scalar<1>
                               : size == 2 ? &commit_scalar<2>
                               : size == 4 ? &commit_scalar<4>
                                           : &commit_scalar<8>;
    const PendingSlot slot = pending_slot(cell, size, size, commit, dirty);
    std::memcpy(slot.value, value, size);
    return slot.bits;
}

} // namespace

void store_scalar(void* cell, const void* value, std::size_t size, std::span<std::uint64_t> dirty,
                  const std::uint64_t* bits) {
    std::uint64_t* const raised = write_scalar(cell, value, size, dirty);
    for (std::size_t i = 0; i < dirty.size(); ++i) {
        raised[i] |= bits[i];
    }
}

void store_scalar(void* cell, const void* value, std::size_t size, std::span<std::uint64_t> dirty,
                  std::size_t bit) {
    write_scalar(cell, value, size, dirty)[bit / 64] |= std::uint64_t{1} << (bit % 64);
}

} // namespace detail

} // namespace tessera::ui
