// SPDX-License-Identifier: MIT
//
// Pipeline cache blob identity (RHI 1.30, ADR-144, issue #1860).
//
// A backend's pipeline cache (`VkPipelineCache` data, `ID3D12PipelineLibrary` data) is opaque to
// Tessera; only its identity and load/serialize contract cross the RHI seam. `DeviceIdentity` names
// the device/driver generation a blob belongs to (UUIDs and version fields), so a blob produced on
// another device or driver is dropped before reaching the driver. App and framework versions are
// part of the cache-store key, not of the device identity.

#pragma once

#include "tessera/rendering/rhi/types.hpp"
#include "tessera/rendering/rhi/version.hpp"

#include <array>
#include <cstdint>

namespace tessera::rendering::rhi {

struct DeviceIdentity {
    Backend backend = Backend::Null;
    std::uint32_t rhi_version = kRhiVersion;
    std::array<std::uint8_t, 16> device_uuid{};
    std::array<std::uint8_t, 16> driver_uuid{};
    std::uint32_t driver_id = 0;
    std::uint32_t driver_version = 0;
    std::uint32_t vendor_id = 0;
    std::uint32_t device_id = 0;

    [[nodiscard]] bool operator==(const DeviceIdentity&) const noexcept = default;
};

} // namespace tessera::rendering::rhi
