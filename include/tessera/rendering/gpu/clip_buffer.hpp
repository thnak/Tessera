// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/clip_records.hpp"
#include "tessera/rendering/gpu/gradient_table.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace tessera::rendering::gpu {

// The per-frame clip-record buffer (ADR-068 slice 3, issue #671).
//
// One `BufferUsage::Storage` buffer per frame in flight, rotated at frame start the same way the
// vertex arena rotates its slots: a slot is only reused once `frames_in_flight` frames have
// completed, so a frame never rewrites a buffer a submission still reads.
//
// Uploads are incremental. A frame interns sets as it pushes clips, and both the record area and
// the set-range area are append-only within a frame, so each upload writes only what was added
// since the last one. A frame that pushes no clips uploads nothing at all.
//
// The buffer is created lazily on the first upload, so a device without the capability (or a frame
// that never clips) allocates nothing.
//
// The same buffer carries the frame's gradient records and stop ramps after the clip area
// (gradient_records.hpp, ADR-076). They share the one binding because the pipeline layout already
// declares exactly one storage buffer, and they follow the same append-only rule, so one upload
// call and one slot rotation serve both.
class ClipBuffer {
public:
    ClipBuffer(rhi::Device& device, std::uint32_t frames_in_flight);
    ~ClipBuffer();

    ClipBuffer(const ClipBuffer&) = delete;
    ClipBuffer& operator=(const ClipBuffer&) = delete;

    // True when this device can bind a storage buffer, so the renderer may use the record path.
    // False means the caller keeps the push-constant path (ADR-068 section 5).
    [[nodiscard]] bool supported() const;

    // Grows the rotation to at least `slots` buffers, and gives the extra ones back; see
    // VertexArena::reserve_slots and VertexArena::shrink_slots.
    void reserve_slots(std::uint32_t slots);
    void shrink_slots(std::uint32_t slots);

    [[nodiscard]] std::uint32_t slot_count() const {
        return static_cast<std::uint32_t>(slots_.size());
    }

    // Rotates to the next slot and forgets what the previous frame uploaded. Called at frame start.
    void begin_frame();

    // Uploads `records` and `sets` for the current frame, writing only what changed since the last
    // call. Returns the buffer to bind, or nullptr when there is nothing to bind (no clips this
    // frame, or the device has no storage buffers).
    //
    // `records` is the frame's full record list, `sets` its full set list and `vertices` the
    // polygon vertex pool (ADR-068 slice 5); the class tracks how much of each it has already
    // written. The records and the vertices must be append-only within a frame, which is what
    // ClipStateTable guarantees. `gradients` is the frame's gradient table, append-only the same
    // way; null uploads none (a test that drives the clip area alone).
    [[nodiscard]] rhi::Buffer* upload(const std::vector<clip::ClipRecord>& records,
                                      const std::vector<clip::ClipSetRange>& sets,
                                      const std::vector<clip::ClipVertex>& vertices,
                                      const GradientTable* gradients = nullptr);

    // Bytes written by upload() since begin_frame(), and the number of upload() calls that wrote
    // the buffer. Counters only: they let the benchmark's stage profile report the clip/gradient
    // side of a frame's upload next to its vertex bytes without a second bookkeeping path.
    [[nodiscard]] std::uint64_t uploaded_bytes() const {
        return uploaded_bytes_;
    }
    [[nodiscard]] std::uint32_t upload_calls() const {
        return upload_calls_;
    }

    // The buffer the current frame last uploaded, or nullptr. The renderer binds this before a
    // draw.
    [[nodiscard]] rhi::Buffer* buffer() const {
        return current_ != nullptr ? current_->buffer.get() : nullptr;
    }

private:
    struct Slot {
        std::unique_ptr<rhi::Buffer> buffer;
        // How much of the frame's record and set lists this slot already holds.
        std::uint32_t uploaded_records = 0;
        std::uint32_t uploaded_sets = 0;
        std::uint32_t uploaded_vertices = 0;
        std::uint32_t uploaded_gradients = 0;
        std::uint32_t uploaded_stops = 0;
    };

    void ensure_capacity(Slot& slot);

    rhi::Device* device_ = nullptr;
    std::vector<Slot> slots_;
    std::uint32_t slot_index_ = 0;
    Slot* current_ = nullptr;
    std::uint64_t uploaded_bytes_ = 0;
    std::uint32_t upload_calls_ = 0;
};

} // namespace tessera::rendering::gpu
