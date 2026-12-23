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
    case PixelFormat::Bgr8:
    case PixelFormat::Bayer8:
    case PixelFormat::Bayer16:
    case PixelFormat::Nv12:
    case PixelFormat::Yuy2:
        return std::nullopt;
    }
    return std::nullopt;
}

namespace {

bool copies_bytes(const ImageDesc& desc, const DisplaySettings& display) {
    return upload_format(desc.format) && (display.is_default() || !is_sensor_format(desc.format));
}

} // namespace

std::optional<rhi::TextureFormat> destination_format(const rhi::Device& device,
                                                     const ImageDesc& desc,
                                                     const UploadConfig& config) {
    if (!device.supports_buffer_texture_copy()) {
        return std::nullopt;
    }
    if (copies_bytes(desc, config.display)) {
        return upload_format(desc.format);
    }
    const DisplaySettings display = is_sensor_format(desc.format) ? config.display
                                                                  : DisplaySettings{};
    if (conversion_support(device, desc, display, config.max_band_bytes) !=
        ConvertSupport::Supported) {
        return std::nullopt;
    }
    return rhi::TextureFormat::R8G8B8A8Unorm;
}

namespace {

enum class SlotState : std::uint8_t { Free, Filling, Filled, FillFailed, InFlight };

struct Slot {
    std::atomic<SlotState> state{SlotState::Free};
    std::unique_ptr<rhi::Buffer> staging;
    std::unique_ptr<FrameConverter> converter;
    bool converting = false;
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
        if (slot.converting) {
            if (!slot.converter->write(slot.frame)) {
                result = SlotState::FillFailed;
            }
        } else if (desc.pitch() == slot.pitch) {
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

    // `bytes` are about to replace the `held` ones of a slot.
    [[nodiscard]] bool fits_budget(std::size_t held, std::size_t bytes) const noexcept {
        return config.max_staging_bytes == 0 ||
               stats.staging_bytes - held + bytes <= config.max_staging_bytes;
    }
    [[nodiscard]] UploadStatus prepare_staging(Slot& slot, std::size_t bytes) {
        if (slot.staging != nullptr && slot.staging->size() >= bytes) {
            return UploadStatus::Started;
        }
        const std::size_t held = slot.staging != nullptr ? slot.staging->size() : 0U;
        if (!fits_budget(held, bytes)) {
            return UploadStatus::OverBudget;
        }
        slot.staging.reset();
        stats.staging_bytes -= held;
        try {
            slot.staging = device->create_buffer({bytes, rhi::BufferUsage::Staging});
        } catch (const std::exception&) {
            device->report_allocation_failure();
            ++stats.failed;
            return UploadStatus::Failed;
        }
        stats.staging_bytes += bytes;
        return UploadStatus::Started;
    }
    // A conversion holds its own source and output buffers, charged to the same budget.
    [[nodiscard]] UploadStatus prepare_converter(Slot& slot, const ImageDesc& desc) {
        if (slot.converter == nullptr) {
            slot.converter = std::make_unique<FrameConverter>(*device, config.max_band_bytes);
        }
        const std::size_t held = slot.converter->device_bytes();
        if (!fits_budget(held, slot.converter->planned_bytes(desc))) {
            return UploadStatus::OverBudget;
        }
        UploadStatus status = UploadStatus::Started;
        const DisplaySettings display =
            is_sensor_format(desc.format) ? config.display : DisplaySettings{};
        try {
            if (slot.converter->prepare(desc, display) != ConvertSupport::Supported) {
                status = UploadStatus::Unsupported;
            }
        } catch (const std::exception&) {
            device->report_allocation_failure();
            ++stats.failed;
            status = UploadStatus::Failed;
        }
        stats.staging_bytes += slot.converter->device_bytes() - held;
        return status;
    }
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
    const ImageDesc desc = frame.desc();
    const std::optional<rhi::TextureFormat> format =
        destination_format(*core.device, desc, core.config);
    if (!format || destination.format() != *format || destination.extent().width != desc.width ||
        destination.extent().height != desc.height) {
        return UploadStatus::Unsupported;
    }
    Slot* const slot = core.free_slot();
    if (slot == nullptr) {
        ++core.stats.refused_busy;
        return UploadStatus::Busy;
    }
    slot->converting = !copies_bytes(desc, core.config.display);
    const std::size_t pitch = rhi::aligned_texture_copy_pitch(desc.width, *format);
    const UploadStatus room =
        slot->converting ? core.prepare_converter(*slot, desc)
                         : core.prepare_staging(*slot, pitch * desc.height);
    if (room != UploadStatus::Started) {
        return room;
    }
    slot->meta = frame.meta();
    slot->pitch = pitch;
    slot->bytes = desc.row_bytes() * desc.row_count();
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
            if (slot->converting) {
                slot->converter->record(*slot->commands, *slot->destination);
            } else {
                const rhi::Extent2D extent = slot->destination->extent();
                slot->commands->copy_buffer_to_texture(
                    *slot->staging, *slot->destination,
                    {{0, 0, extent.width, extent.height}, 0, slot->pitch});
            }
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
