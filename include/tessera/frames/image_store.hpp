// SPDX-License-Identifier: MIT
//
// `ImageStore`: the bounded table that gives a handle a TSX-visible name, the
// `tessera-image:<id>.<generation>` string of the owner's answer to Q9 (issue #1839). A released or
// evicted id never resolves to another image: the generation moves on.

#pragma once

#include "tessera/frames/image.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string_view>
#include <vector>

namespace tessera::frames {

struct ImageId {
    std::uint32_t index = 0;
    std::uint32_t generation = 0; // 0 names nothing

    [[nodiscard]] friend bool operator==(const ImageId&, const ImageId&) = default;
};

inline constexpr std::string_view kImageScheme = "tessera-image:";

struct ImageSrc {
    std::array<char, 36> text{}; // the scheme, two 10-digit numbers and the dot
    std::size_t size = 0;

    [[nodiscard]] std::string_view view() const noexcept {
        return {text.data(), size};
    }
};

[[nodiscard]] ImageSrc format_image_src(ImageId id) noexcept;
[[nodiscard]] std::optional<ImageId> parse_image_src(std::string_view src) noexcept;

// Thread-safe. Entries are allocated once. When the table or the byte budget is full, the oldest
// entry nobody else holds is evicted; entries in use are never taken away.
class ImageStore {
public:
    ImageStore(std::size_t capacity, std::size_t max_bytes);
    ImageStore(const ImageStore&) = delete;
    ImageStore& operator=(const ImageStore&) = delete;

    // Empty when the handle is empty or no room can be made.
    [[nodiscard]] std::optional<ImageId> put(ImageHandle image);
    void release(ImageId id);
    // An empty handle for a stale or unknown id.
    [[nodiscard]] ImageHandle resolve(ImageId id) const;

    [[nodiscard]] std::size_t size() const;
    [[nodiscard]] std::size_t bytes() const;
    [[nodiscard]] std::uint64_t evicted() const;

private:
    struct Entry {
        ImageHandle image;
        std::uint32_t generation = 0;
        std::uint64_t order = 0;
    };

    void drop(Entry& entry) noexcept;
    [[nodiscard]] bool evict_oldest() noexcept;

    mutable std::mutex mutex_;
    std::vector<Entry> entries_;
    std::size_t max_bytes_;
    std::size_t bytes_ = 0;
    std::uint64_t next_order_ = 1;
    std::uint64_t evicted_ = 0;
};

} // namespace tessera::frames
