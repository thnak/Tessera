// SPDX-License-Identifier: MIT

#include "tessera/frames/image_store.hpp"

#include <charconv>

namespace tessera::frames {

ImageSrc format_image_src(ImageId id) noexcept {
    ImageSrc src;
    char* out = src.text.data();
    char* const end = out + src.text.size();
    out += kImageScheme.copy(out, kImageScheme.size());
    out = std::to_chars(out, end, id.index).ptr;
    *out++ = '.';
    out = std::to_chars(out, end, id.generation).ptr;
    src.size = static_cast<std::size_t>(out - src.text.data());
    return src;
}

std::optional<ImageId> parse_image_src(std::string_view src) noexcept {
    if (!src.starts_with(kImageScheme)) {
        return std::nullopt;
    }
    src.remove_prefix(kImageScheme.size());
    const char* const end = src.data() + src.size();
    ImageId id;
    const auto index = std::from_chars(src.data(), end, id.index);
    if (index.ec != std::errc{} || index.ptr == end || *index.ptr != '.') {
        return std::nullopt;
    }
    const auto generation = std::from_chars(index.ptr + 1, end, id.generation);
    if (generation.ec != std::errc{} || generation.ptr != end || id.generation == 0) {
        return std::nullopt;
    }
    return id;
}

ImageStore::ImageStore(std::size_t capacity, std::size_t max_bytes)
    : entries_(capacity),
      max_bytes_(max_bytes) {}

void ImageStore::drop(Entry& entry) noexcept {
    bytes_ -= entry.image.desc().byte_size();
    entry.image.reset();
}

bool ImageStore::evict_oldest() noexcept {
    Entry* oldest = nullptr;
    for (Entry& entry : entries_) {
        if (entry.image && entry.image.use_count() == 1 &&
            (oldest == nullptr || entry.order < oldest->order)) {
            oldest = &entry;
        }
    }
    if (oldest == nullptr) {
        return false;
    }
    drop(*oldest);
    ++evicted_;
    return true;
}

std::optional<ImageId> ImageStore::put(ImageHandle image) {
    if (!image || image.desc().byte_size() > max_bytes_) {
        return std::nullopt;
    }
    const std::size_t size = image.desc().byte_size();
    const std::lock_guard lock(mutex_);
    while (bytes_ + size > max_bytes_) {
        if (!evict_oldest()) {
            return std::nullopt;
        }
    }
    for (;;) {
        for (std::size_t index = 0; index < entries_.size(); ++index) {
            Entry& entry = entries_[index];
            if (entry.image) {
                continue;
            }
            entry.image = std::move(image);
            entry.generation = entry.generation + 1U == 0 ? 1U : entry.generation + 1U;
            entry.order = next_order_++;
            bytes_ += size;
            return ImageId{static_cast<std::uint32_t>(index), entry.generation};
        }
        if (!evict_oldest()) {
            return std::nullopt;
        }
    }
}

void ImageStore::release(ImageId id) {
    const std::lock_guard lock(mutex_);
    if (id.index < entries_.size()) {
        Entry& entry = entries_[id.index];
        if (entry.image && entry.generation == id.generation) {
            drop(entry);
        }
    }
}

ImageHandle ImageStore::resolve(ImageId id) const {
    const std::lock_guard lock(mutex_);
    if (id.index >= entries_.size() || entries_[id.index].generation != id.generation) {
        return {};
    }
    return entries_[id.index].image;
}

std::size_t ImageStore::size() const {
    const std::lock_guard lock(mutex_);
    std::size_t count = 0;
    for (const Entry& entry : entries_) {
        count += entry.image ? 1U : 0U;
    }
    return count;
}

std::size_t ImageStore::bytes() const {
    const std::lock_guard lock(mutex_);
    return bytes_;
}

std::uint64_t ImageStore::evicted() const {
    const std::lock_guard lock(mutex_);
    return evicted_;
}

} // namespace tessera::frames
