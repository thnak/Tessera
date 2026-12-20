// SPDX-License-Identifier: MIT
//
// The shared pipeline cache blob envelope (ADR-145, issue #1860). Kept under src/ because the byte
// layout is backend implementation, not public contract: `Device::load_pipeline_cache` accepts what
// `Device::pipeline_cache_data` produced on a matching `DeviceIdentity`, and everything else is
// dropped.
//
// Layout, little-endian, 80-byte header followed by the driver payload:
//
//   0  4  magic "TSPC"
//   4  2  format version (1)
//   6  2  reserved (0)
//   8  4  backend
//  12  4  rhi version
//  16 16  device UUID
//  32 16  driver UUID
//  48  4  driver id
//  52  4  driver version
//  56  4  vendor id
//  60  4  device id
//  64  8  payload length
//  72  8  FNV-1a 64 of bytes 0..72 and the payload
//

#pragma once

#include "tessera/rendering/rhi/pipeline_cache.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace tessera::rendering::rhi_detail {

// Shared by every backend that implements the RHI 1.30 blob methods.
inline constexpr std::size_t kPipelineCacheBlobHeaderBytes = 80;
inline constexpr std::uint16_t kPipelineCacheBlobVersion = 1;

struct PipelineCacheBlobView {
    rhi::DeviceIdentity identity;
    std::span<const std::uint8_t> payload;
};

[[nodiscard]] std::vector<std::uint8_t>
encode_pipeline_cache_blob(const rhi::DeviceIdentity& identity,
                           std::span<const std::uint8_t> payload);

// True only when the envelope is intact, its checksum matches, and `identity` equals `expected`.
[[nodiscard]] bool decode_pipeline_cache_blob(std::span<const std::uint8_t> blob,
                                              const rhi::DeviceIdentity& expected,
                                              PipelineCacheBlobView& out);

} // namespace tessera::rendering::rhi_detail
