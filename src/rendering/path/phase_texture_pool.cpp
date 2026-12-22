// SPDX-License-Identifier: MIT

#include "phase_texture_pool.hpp"

#include <algorithm>
#include <utility>

namespace tessera::rendering::path {
namespace {

constexpr std::size_t kMaxStreams = 64;
constexpr std::uint64_t kIdleEpochs = 120; // about two seconds of frames

// `key` without the dash phase, which lives only in `path_id`/`path_version`.
[[nodiscard]] PathTextureKey geometry_of(const PathTextureKey& key) {
    PathTextureKey geometry = key;
    geometry.path_id = key.document_geometry_id;
    geometry.path_version = key.document_geometry_version;
    return geometry;
}

} // namespace

PhaseTexturePool::Slot* PhaseTexturePool::find(const PathTextureKey& key) {
    for (Slot& slot : slots_) {
        if (slot.valid && slot.key == key) {
            slot.used_epoch = epoch_;
            return &slot;
        }
    }
    return nullptr;
}

bool PhaseTexturePool::phase_moved(const PathTextureKey& key) {
    const PathTextureKey geometry = geometry_of(key);
    for (Stream& stream : streams_) {
        if (stream.geometry == geometry) {
            const bool moved = !(stream.last == key);
            stream.last = key;
            stream.seen_epoch = epoch_;
            return moved;
        }
    }
    if (streams_.size() >= kMaxStreams) {
        streams_.erase(std::min_element(
            streams_.begin(), streams_.end(),
            [](const Stream& lhs, const Stream& rhs) { return lhs.seen_epoch < rhs.seen_epoch; }));
    }
    streams_.push_back(Stream{geometry, key, epoch_});
    return false;
}

void PhaseTexturePool::destroy(std::size_t index) {
    bytes_ -= slots_[index].bytes;
    slots_.erase(slots_.begin() + static_cast<std::ptrdiff_t>(index));
}

PhaseTexturePool::Slot* PhaseTexturePool::prepare(const PathTextureKey& key, rhi::Extent2D extent,
                                                  std::uint64_t bytes) {
    if (!phase_moved(key) || bytes > max_bytes_ || max_entries_ == 0) {
        return nullptr;
    }
    const PathTextureKey geometry = geometry_of(key);
    Slot* free_slot = nullptr;
    for (Slot& slot : slots_) {
        if (finished(slot) && geometry_of(slot.key) == geometry &&
            slot.extent.width == extent.width && slot.extent.height == extent.height &&
            (free_slot == nullptr || slot.used_epoch < free_slot->used_epoch)) {
            free_slot = &slot;
        }
    }
    if (free_slot == nullptr) {
        // Room for one more: the slots of other geometries go first, oldest first.
        while (slots_.size() >= max_entries_ || bytes_ + bytes > max_bytes_) {
            const auto oldest = std::min_element(
                slots_.begin(), slots_.end(),
                [](const Slot& lhs, const Slot& rhs) { return lhs.used_epoch < rhs.used_epoch; });
            if (oldest == slots_.end() || !finished(*oldest)) {
                return nullptr;
            }
            destroy(static_cast<std::size_t>(oldest - slots_.begin()));
        }
        slots_.push_back(Slot{});
        free_slot = &slots_.back();
        free_slot->extent = extent;
        free_slot->bytes = bytes;
        bytes_ += bytes;
    }
    free_slot->key = key;
    free_slot->used_epoch = epoch_;
    free_slot->valid = false;
    return free_slot;
}

void PhaseTexturePool::invalidate(const PathTextureKey& key) {
    for (Slot& slot : slots_) {
        if (slot.key == key) {
            slot.valid = false;
        }
    }
}

void PhaseTexturePool::end_epoch() {
    ++epoch_;
    for (std::size_t index = slots_.size(); index-- > 0;) {
        if (slots_[index].used_epoch + kIdleEpochs < epoch_) {
            destroy(index);
        }
    }
}

void PhaseTexturePool::clear() {
    slots_.clear();
    streams_.clear();
    bytes_ = 0;
}

} // namespace tessera::rendering::path
