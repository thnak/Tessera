// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/image/image_metadata.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace tessera::rendering::image::detail {

// Combined container scan result used by the registry so decode reads metadata and the ICC profile
// in one pass. `icc_failed` is only meaningful when `icc_present` is true (an embedded profile
// existed but could not be assembled/expanded; `icc_error` is malformed or limit_exceeded).
struct ContainerMetadata {
    ImageMetadata metadata;
    bool icc_present = false;
    bool icc_failed = false;
    ImageError icc_error = ImageError::malformed;
    std::vector<std::uint8_t> icc;
};

// Never throws; bounds-checks every offset and length. `container_malformed` reports a truncated
// chunk/segment structure, while metadata fields still hold whatever was parsed before the break.
[[nodiscard]] ContainerMetadata parse_image_container(std::span<const std::uint8_t> bytes,
                                                      bool* container_malformed = nullptr,
                                                      bool extract_profile = true) noexcept;

} // namespace tessera::rendering::image::detail
