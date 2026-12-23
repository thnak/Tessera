// SPDX-License-Identifier: MIT

#include "tessera/frames/image.hpp"

#include <vector>

namespace tessera::frames {

namespace detail {

struct ImagePoolCore {
    std::unique_ptr<ImageSlot[]> slots;
    std::vector<std::uint8_t> storage;
    std::size_t count = 0;
    std::size_t max_bytes = 0;
};

void add_ref(ImageSlot* slot) noexcept {
    if (slot != nullptr) {
        slot->refs.fetch_add(1, std::memory_order_relaxed);
    }
}

void drop_ref(ImageSlot* slot) noexcept {
    if (slot == nullptr || slot->refs.fetch_sub(1, std::memory_order_acq_rel) != 1) {
        return;
    }
    if (slot->release != nullptr) {
        slot->release(slot->release_context);
        slot->release = nullptr;
    }
    slot->pixels = nullptr;
    // May be the last owner of the storage the slot lives in: touch nothing after the store.
    const std::shared_ptr<ImagePoolCore> owner = std::move(slot->owner);
    slot->claimed.store(false, std::memory_order_release);
}

} // namespace detail

namespace {

detail::ImageSlot* claim(const std::shared_ptr<detail::ImagePoolCore>& core, const ImageDesc& desc,
                         const ImageMeta& meta) {
    if (desc.width == 0 || desc.height == 0 ||
        (desc.stride != 0 && desc.stride < desc.row_bytes())) {
        return nullptr;
    }
    for (std::size_t index = 0; index < core->count; ++index) {
        detail::ImageSlot& slot = core->slots[index];
        bool expected = false;
        if (!slot.claimed.compare_exchange_strong(expected, true, std::memory_order_acquire)) {
            continue;
        }
        slot.desc = desc;
        slot.meta = meta;
        slot.owner = core;
        slot.refs.store(1, std::memory_order_release);
        return &slot;
    }
    return nullptr;
}

} // namespace

ImagePool::ImagePool(std::size_t slots, std::size_t max_bytes)
    : core_(std::make_shared<detail::ImagePoolCore>()) {
    core_->count = slots;
    core_->max_bytes = max_bytes;
    core_->slots = std::make_unique<detail::ImageSlot[]>(slots);
    core_->storage.resize(slots * max_bytes);
    for (std::size_t index = 0; index < slots; ++index) {
        core_->slots[index].storage = core_->storage.data() + index * max_bytes;
    }
}

ImagePool::~ImagePool() = default;

std::optional<ImageWriter> ImagePool::acquire(const ImageDesc& desc, const ImageMeta& meta) {
    if (desc.byte_size() > core_->max_bytes) {
        return std::nullopt;
    }
    detail::ImageSlot* slot = claim(core_, desc, meta);
    if (slot == nullptr) {
        return std::nullopt;
    }
    slot->pixels = slot->storage;
    return ImageWriter(ImageHandle::adopt(slot), {slot->storage, desc.byte_size()});
}

ImageHandle ImagePool::borrow(const ImageDesc& desc, const ImageMeta& meta,
                              const std::uint8_t* pixels, ReleaseBorrowed release, void* context) {
    if (pixels == nullptr) {
        return {};
    }
    detail::ImageSlot* slot = claim(core_, desc, meta);
    if (slot == nullptr) {
        return {};
    }
    slot->pixels = pixels;
    slot->release = release;
    slot->release_context = context;
    return ImageHandle::adopt(slot);
}

std::size_t ImagePool::capacity() const noexcept {
    return core_->count;
}

std::size_t ImagePool::outstanding() const noexcept {
    std::size_t held = 0;
    for (std::size_t index = 0; index < core_->count; ++index) {
        held += core_->slots[index].claimed.load(std::memory_order_acquire) ? 1U : 0U;
    }
    return held;
}

} // namespace tessera::frames
