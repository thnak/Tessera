// SPDX-License-Identifier: MIT

#include "pipeline_cache_blob.hpp"

#include <array>
#include <cstring>
#include <string_view>

namespace tessera::rendering::rhi_detail {
namespace {

constexpr std::string_view kMagic = "TSPC";

void put_u16(std::uint8_t* out, std::uint16_t value) {
    out[0] = static_cast<std::uint8_t>(value & 0xFFU);
    out[1] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
}

void put_u32(std::uint8_t* out, std::uint32_t value) {
    for (int index = 0; index < 4; ++index) {
        out[index] = static_cast<std::uint8_t>((value >> (index * 8)) & 0xFFU);
    }
}

void put_u64(std::uint8_t* out, std::uint64_t value) {
    for (int index = 0; index < 8; ++index) {
        out[index] = static_cast<std::uint8_t>((value >> (index * 8)) & 0xFFU);
    }
}

[[nodiscard]] std::uint16_t get_u16(const std::uint8_t* in) {
    return static_cast<std::uint16_t>(in[0] | (static_cast<std::uint16_t>(in[1]) << 8U));
}

[[nodiscard]] std::uint32_t get_u32(const std::uint8_t* in) {
    std::uint32_t value = 0;
    for (int index = 0; index < 4; ++index) {
        value |= static_cast<std::uint32_t>(in[index]) << (index * 8);
    }
    return value;
}

[[nodiscard]] std::uint64_t get_u64(const std::uint8_t* in) {
    std::uint64_t value = 0;
    for (int index = 0; index < 8; ++index) {
        value |= static_cast<std::uint64_t>(in[index]) << (index * 8);
    }
    return value;
}

[[nodiscard]] std::uint64_t fnv1a(std::span<const std::uint8_t> bytes, std::uint64_t seed) {
    std::uint64_t hash = seed;
    for (const std::uint8_t byte : bytes) {
        hash = (hash ^ byte) * 1099511628211ULL;
    }
    return hash;
}

[[nodiscard]] std::uint64_t checksum(std::span<const std::uint8_t> header,
                                     std::span<const std::uint8_t> payload) {
    constexpr std::uint64_t kOffset = 1469598103934665603ULL;
    return fnv1a(payload, fnv1a(header, kOffset));
}

void write_identity(std::uint8_t* out, const rhi::DeviceIdentity& identity) {
    put_u32(out, static_cast<std::uint32_t>(identity.backend));
    put_u32(out + 4, identity.rhi_version);
    std::memcpy(out + 8, identity.device_uuid.data(), identity.device_uuid.size());
    std::memcpy(out + 24, identity.driver_uuid.data(), identity.driver_uuid.size());
    put_u32(out + 40, identity.driver_id);
    put_u32(out + 44, identity.driver_version);
    put_u32(out + 48, identity.vendor_id);
    put_u32(out + 52, identity.device_id);
}

[[nodiscard]] rhi::DeviceIdentity read_identity(const std::uint8_t* in) {
    rhi::DeviceIdentity identity;
    identity.backend = static_cast<rhi::Backend>(get_u32(in));
    identity.rhi_version = get_u32(in + 4);
    std::memcpy(identity.device_uuid.data(), in + 8, identity.device_uuid.size());
    std::memcpy(identity.driver_uuid.data(), in + 24, identity.driver_uuid.size());
    identity.driver_id = get_u32(in + 40);
    identity.driver_version = get_u32(in + 44);
    identity.vendor_id = get_u32(in + 48);
    identity.device_id = get_u32(in + 52);
    return identity;
}

} // namespace

std::vector<std::uint8_t> encode_pipeline_cache_blob(const rhi::DeviceIdentity& identity,
                                                     std::span<const std::uint8_t> payload) {
    std::vector<std::uint8_t> blob(kPipelineCacheBlobHeaderBytes + payload.size(), 0);
    std::memcpy(blob.data(), kMagic.data(), kMagic.size());
    put_u16(blob.data() + 4, kPipelineCacheBlobVersion);
    put_u16(blob.data() + 6, 0);
    write_identity(blob.data() + 8, identity);
    put_u64(blob.data() + 64, static_cast<std::uint64_t>(payload.size()));
    if (!payload.empty()) {
        std::memcpy(blob.data() + kPipelineCacheBlobHeaderBytes, payload.data(), payload.size());
    }
    const auto header =
        std::span<const std::uint8_t>(blob.data(), kPipelineCacheBlobHeaderBytes - 8);
    put_u64(blob.data() + 72, checksum(header, payload));
    return blob;
}

bool decode_pipeline_cache_blob(std::span<const std::uint8_t> blob,
                                const rhi::DeviceIdentity& expected, PipelineCacheBlobView& out) {
    if (blob.size() < kPipelineCacheBlobHeaderBytes) {
        return false;
    }
    if (std::memcmp(blob.data(), kMagic.data(), kMagic.size()) != 0) {
        return false;
    }
    if (get_u16(blob.data() + 4) != kPipelineCacheBlobVersion) {
        return false;
    }
    if (get_u16(blob.data() + 6) != 0) {
        return false;
    }
    const std::uint64_t payload_size = get_u64(blob.data() + 64);
    if (payload_size != blob.size() - kPipelineCacheBlobHeaderBytes) {
        return false;
    }
    const auto payload = blob.last(static_cast<std::size_t>(payload_size));
    const auto header = blob.first(kPipelineCacheBlobHeaderBytes - 8);
    if (get_u64(blob.data() + 72) != checksum(header, payload)) {
        return false;
    }
    const rhi::DeviceIdentity identity = read_identity(blob.data() + 8);
    if (!(identity == expected)) {
        return false;
    }
    out.identity = identity;
    out.payload = payload;
    return true;
}

} // namespace tessera::rendering::rhi_detail
