// SPDX-License-Identifier: MIT

#include "tessera/frames/streaming_uploader.hpp"

#include <algorithm>
#include <exception>
#include <vector>

namespace tessera::frames {

namespace rhi = tessera::rendering::rhi;

std::optional<rhi::TextureFormat> upload_format(PixelFormat format) {
    switch (format) {
    case PixelFormat::Gray8:
        return rhi::TextureFormat::R8Unorm;
    case PixelFormat::Rgba8:
        return rhi::TextureFormat::R8G8B8A8Unorm;
    case PixelFormat::Bgra8:
        return rhi::TextureFormat::B8G8R8A8Unorm;
    case PixelFormat::Gray16:
    case PixelFormat::Rgb8:
        return std::nullopt;
    }
    return std::nullopt;
}

namespace {

enum class SlotState : std::uint8_t { Free, Filling, Filled, FillFailed, InFlight };

struct Slot {
    std::atomic<SlotState> state{SlotState::Free};
    std::unique_ptr<rhi::Buffer> staging;
    std::unique_ptr<rhi::CommandList> commands;
    ImageHandle frame;
    rhi::Texture* destination = nullptr;
    ImageMeta meta;
    std::size_t pitch = 0;
    std::size_t bytes = 0;
    std::uint64_t ticket = 0;
    void (*filled)(void*) noexcept = nullptr;
    void* filled_context = nullptr;
    // Set while a worker owns the slot, so a late job never writes into freed memory.
    std::shared_ptr<void> keep;
};

void fill(void* argument) noexcept {
    Slot& slot = *static_cast<Slot*>(argument);
    SlotState result = SlotState::Filled;
    try {
        const ImageDesc& desc = slot.frame.desc();
        const std::uint8_t* source = slot.frame.pixels().data();
        if (desc.pitch() == slot.pitch) {
            slot.staging->write(source, desc.byte_size(), 0);
        } else {
            for (std::uint32_t row = 0; row < desc.height; ++row) {
                slot.staging->write(source + row * desc.pitch(), desc.row_bytes(),
                                    row * slot.pitch);
            }
        }
    } catch (const std::exception&) {
        result = SlotState::FillFailed; // a lost device; reported by `submit`
    }
    slot.frame.reset();
    const auto filled = slot.filled;
    void* const context = slot.filled_context;
    const std::shared_ptr<void> keep = std::move(slot.keep);
    slot.state.store(result, std::memory_order_release);
    if (filled != nullptr) {
        filled(context);
    }
}

} // namespace

struct StreamingUploader::Core {
    rhi::Device* device = nullptr;
    UploadConfig config;
    std::vector<Slot> slots;
    UploadStats stats;
    ImageMeta submitted;
    std::uint64_t next_ticket = 0;

    [[nodiscard]] Slot* free_slot() noexcept {
        for (Slot& slot : slots) {
            if (slot.state.load(std::memory_order_acquire) == SlotState::Free) {
                return &slot;
            }
        }
        return nullptr;
    }
    void release(Slot& slot) noexcept {
        slot.destination = nullptr;
        slot.state.store(SlotState::Free, std::memory_order_release);
    }
    [[nodiscard]] Slot* oldest_pending() noexcept {
        Slot* oldest = nullptr;
        for (Slot& slot : slots) {
            const SlotState state = slot.state.load(std::memory_order_acquire);
            if (state != SlotState::Free && state != SlotState::InFlight &&
                (oldest == nullptr || slot.ticket < oldest->ticket)) {
                oldest = &slot;
            }
        }
        return oldest;
    }
};

StreamingUploader::StreamingUploader(rhi::Device& device, UploadConfig config)
    : core_(std::make_shared<Core>()) {
    core_->device = &device;
    core_->config = config;
    core_->slots = std::vector<Slot>(std::max(config.slots, 1U));
}

StreamingUploader::~StreamingUploader() {
    constexpr std::uint64_t kTeardownWaitMs = 1000;
    for (Slot& slot : core_->slots) {
        if (slot.state.load(std::memory_order_acquire) == SlotState::InFlight &&
            !slot.commands->is_complete()) {
            (void)slot.commands->wait(kTeardownWaitMs);
        }
    }
}

UploadStatus StreamingUploader::begin(ImageHandle frame, rhi::Texture& destination) {
    Core& core = *core_;
    if (!frame) {
        return UploadStatus::Unsupported;
    }
    const ImageDesc& desc = frame.desc();
    const std::optional<rhi::TextureFormat> format = upload_format(desc.format);
    if (!format || destination.format() != *format || destination.extent().width != desc.width ||
        destination.extent().height != desc.height ||
        !core.device->supports_buffer_texture_copy()) {
        return UploadStatus::Unsupported;
    }
    Slot* const slot = core.free_slot();
    if (slot == nullptr) {
        ++core.stats.refused_busy;
        return UploadStatus::Busy;
    }
    const std::size_t pitch = rhi::aligned_texture_copy_pitch(desc.width, *format);
    const std::size_t bytes = pitch * desc.height;
    if (slot->staging == nullptr || slot->staging->size() < bytes) {
        const std::size_t held = slot->staging != nullptr ? slot->staging->size() : 0U;
        if (core.config.max_staging_bytes != 0 &&
            core.stats.staging_bytes - held + bytes > core.config.max_staging_bytes) {
            return UploadStatus::OverBudget;
        }
        slot->staging.reset();
        core.stats.staging_bytes -= held;
        try {
            slot->staging = core.device->create_buffer({bytes, rhi::BufferUsage::Staging});
        } catch (const std::exception&) {
            core.device->report_allocation_failure();
            ++core.stats.failed;
            return UploadStatus::Failed;
        }
        core.stats.staging_bytes += bytes;
    }
    slot->meta = frame.meta();
    slot->pitch = pitch;
    slot->bytes = desc.row_bytes() * desc.height;
    slot->frame = std::move(frame);
    slot->destination = &destination;
    slot->ticket = ++core.next_ticket;
    slot->filled = core.config.filled;
    slot->filled_context = core.config.filled_context;
    slot->keep = core_;
    slot->state.store(SlotState::Filling, std::memory_order_release);
    if (core.config.dispatch == nullptr ||
        !core.config.dispatch(core.config.dispatch_context, &fill, slot)) {
        slot->filled = nullptr; // the caller is already on the UI thread
        fill(slot);
    }
    return UploadStatus::Started;
}

std::uint32_t StreamingUploader::submit() {
    Core& core = *core_;
    std::uint32_t submitted = 0;
    // Oldest first, stopping at one still filling, so a texture never goes back in time.
    while (Slot* const slot = core.oldest_pending()) {
        const SlotState state = slot->state.load(std::memory_order_acquire);
        if (state == SlotState::Filling) {
            break;
        }
        if (state == SlotState::FillFailed) {
            ++core.stats.failed;
            core.release(*slot);
            continue;
        }
        try {
            slot->commands = core.device->create_command_list();
            const rhi::Extent2D extent = slot->destination->extent();
            slot->commands->copy_buffer_to_texture(
                *slot->staging, *slot->destination,
                {{0, 0, extent.width, extent.height}, 0, slot->pitch});
            slot->commands->submit_async();
        } catch (const std::exception&) {
            ++core.stats.failed;
            core.release(*slot);
            continue;
        }
        slot->state.store(SlotState::InFlight, std::memory_order_release);
        core.submitted = slot->meta;
        core.stats.frames += 1;
        core.stats.bytes += slot->bytes;
        ++submitted;
    }
    return submitted;
}

void StreamingUploader::poll(double now_s) {
    Core& core = *core_;
    for (Slot& slot : core.slots) {
        if (slot.state.load(std::memory_order_acquire) != SlotState::InFlight ||
            !slot.commands->is_complete()) {
            continue;
        }
        core.stats.last_latency_s = now_s - slot.meta.source_time_s;
        core.stats.max_latency_s = std::max(core.stats.max_latency_s, core.stats.last_latency_s);
        slot.commands.reset();
        core.release(slot);
    }
}

bool StreamingUploader::has_free_slot() const noexcept {
    return core_->free_slot() != nullptr;
}

bool StreamingUploader::idle() const noexcept {
    return std::ranges::all_of(core_->slots, [](const Slot& slot) {
        return slot.state.load(std::memory_order_acquire) == SlotState::Free;
    });
}

UploadStats StreamingUploader::stats() const noexcept {
    UploadStats stats = core_->stats;
    for (const Slot& slot : core_->slots) {
        stats.queue_depth +=
            slot.state.load(std::memory_order_acquire) != SlotState::Free ? 1U : 0U;
    }
    return stats;
}

const ImageMeta& StreamingUploader::submitted_meta() const noexcept {
    return core_->submitted;
}

} // namespace tessera::frames
