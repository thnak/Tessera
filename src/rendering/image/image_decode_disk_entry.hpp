// SPDX-License-Identifier: MIT
//
// The payload of one `decoded-images` cache entry (ADR-145 decision 2): the decoded RGBA8 raster
// plus the fields needed to prove it is still the right decode. Internal to
// `tessera_image_disk_tier`.
//
// The shared `CacheStore` already wraps every file in an integrity-checked envelope and drops a
// corrupt one; this inner envelope exists because a valid file may still hold the wrong decode (a
// hand-edited or stale-format payload): it carries the size, stride, target, content hash and
// format version, and its own checksum. Decoding is strict: any mismatch is `nullopt`, which the
// tier treats as "drop the entry and decode cold", never as an error a caller sees.

#pragma once

#include "tessera/rendering/image/image_decode_cache.hpp"
#include "tessera/rendering/image/image_loader.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::rendering::image::disk_detail {

struct EntryExpectation {
    std::uint64_t content_hash = 0;
    ImageLimits limits;
    DecodeTarget target;
    std::uint32_t format_version = 0;
};

// Deterministic little-endian encoding of `image` for `target` at `format_version`.
[[nodiscard]] std::string encode_entry(const DecodedImage& image, DecodeTarget target,
                                       std::uint32_t format_version);

// Parses and validates one entry against what the caller asked for and the decode limits. Returns
// nullopt for a corrupt payload, a future/older format version, a different content hash or target,
// or a raster outside `expectation.limits` (the last check also makes a hostile entry harmless).
[[nodiscard]] std::optional<DecodedImage> decode_entry(std::string_view bytes,
                                                       const EntryExpectation& expectation);

} // namespace tessera::rendering::image::disk_detail
