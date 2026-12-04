// SPDX-License-Identifier: MIT

// The structure journal (ADR-089 slice 1): a ring of the last StructureJournal::kCapacity
// structural changes. `scene_structure_epoch()` is its head, so the epoch and the journal cannot
// disagree.

#include "tessera/ui/scene/structure_epoch.hpp"
#include "tessera/ui/scene/structure_journal.hpp"

#include <array>
#include <atomic>
#include <mutex>

namespace tessera::ui {

namespace {

struct JournalState {
    std::mutex mutex;
    std::array<StructureChange, StructureJournal::kCapacity> ring{};
    // Written under the mutex after the record is in the ring; read lock-free by head().
    std::atomic<std::uint64_t> head{0};
};

JournalState& state() noexcept {
    static JournalState instance;
    return instance;
}

} // namespace

StructureJournal::Cursor StructureJournal::head() const noexcept {
    return state().head.load(std::memory_order_acquire);
}

bool StructureJournal::read_since(Cursor cursor, std::vector<StructureChange>& out) const {
    out.clear();
    JournalState& s = state();
    const std::lock_guard lock(s.mutex);
    const std::uint64_t head_now = s.head.load(std::memory_order_relaxed);
    if (cursor > head_now || head_now - cursor > kCapacity) {
        return false;
    }
    out.reserve(static_cast<std::size_t>(head_now - cursor));
    for (std::uint64_t at = cursor; at < head_now; ++at) {
        out.push_back(s.ring[static_cast<std::size_t>(at % kCapacity)]);
    }
    return true;
}

std::uint64_t StructureJournal::dropped() const noexcept {
    const std::uint64_t recorded = head();
    return recorded > kCapacity ? recorded - kCapacity : 0;
}

const StructureJournal& scene_structure_journal() noexcept {
    static const StructureJournal journal;
    return journal;
}

void record_structure_change(const StructureChange& change) noexcept {
    JournalState& s = state();
    const std::lock_guard lock(s.mutex);
    const std::uint64_t at = s.head.load(std::memory_order_relaxed);
    s.ring[static_cast<std::size_t>(at % StructureJournal::kCapacity)] = change;
    s.head.store(at + 1, std::memory_order_release);
}

std::uint64_t scene_structure_epoch() noexcept {
    return scene_structure_journal().head();
}

} // namespace tessera::ui
