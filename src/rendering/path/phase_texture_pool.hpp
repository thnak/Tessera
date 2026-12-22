// SPDX-License-Identifier: MIT
//
// Reusable textures for dashed documents whose phase moves every frame (an animated
// `stroke-dashoffset`). Internal to PathTextureCache; not a public header.

#pragma once

#include "tessera/rendering/path/path_texture_key.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace tessera::rendering::path {

// Every phase is another set of pixels, so it is another texture key. In the LRU an animation would
// create one texture per frame and push the icons out. Here it writes over its own textures: a slot
// is free again once the frame that drew it is finished, so a steady animation settles on the few
// textures its frames in flight need.
//
// The first phase of a geometry is not taken (prepare() returns null and the caller uses the LRU):
// a dashed icon that never moves is an ordinary cached texture. A slot is only reused for the same
// geometry and raster size, and slots nobody drew for kIdleEpochs are destroyed.
class PhaseTexturePool {
public:
    struct Slot {
        PathTextureKey key;
        std::unique_ptr<rhi::Texture> texture; // null until the caller creates it
        rhi::Extent2D extent;
        std::uint64_t bytes = 0;
        std::uint64_t used_epoch = 0;
        bool valid = false; // the texture holds (or has queued) the pixels of `key`
    };

    PhaseTexturePool(std::size_t max_entries, std::uint64_t max_bytes)
        : max_entries_(max_entries),
          max_bytes_(max_bytes) {}

    // The slot holding exactly `key`, marked as drawn this epoch, or null.
    [[nodiscard]] Slot* find(const PathTextureKey& key);

    // A slot to raster `key` into, or null when the caller should use the LRU: the geometry's
    // first phase, or no room. The slot is invalid until the caller sets `valid`.
    // The pointer lives until the next prepare(), end_epoch() or clear().
    [[nodiscard]] Slot* prepare(const PathTextureKey& key, rhi::Extent2D extent,
                                std::uint64_t bytes);

    // Forgets the pixels of `key` (its queued raster failed); the texture stays reusable.
    void invalidate(const PathTextureKey& key);

    // PathTextureCache::end_frame(): every frame but the one just submitted has finished.
    void end_epoch();

    void clear();

    [[nodiscard]] std::size_t size() const {
        return slots_.size();
    }
    [[nodiscard]] std::uint64_t bytes() const {
        return bytes_;
    }

private:
    // A geometry seen with a dash phase, and the last key it was asked for.
    struct Stream {
        PathTextureKey geometry;
        PathTextureKey last;
        std::uint64_t seen_epoch = 0;
    };

    [[nodiscard]] bool finished(const Slot& slot) const {
        // The frame submitted right before an end_epoch() may still be running after it.
        return slot.used_epoch + 2 <= epoch_;
    }
    [[nodiscard]] bool phase_moved(const PathTextureKey& key);
    void destroy(std::size_t index);

    std::size_t max_entries_;
    std::uint64_t max_bytes_;
    std::uint64_t bytes_ = 0;
    std::uint64_t epoch_ = 0;
    std::vector<Slot> slots_;
    std::vector<Stream> streams_;
};

} // namespace tessera::rendering::path
