// SPDX-License-Identifier: MIT
//
// D3D12 pipeline library persistence (RHI 1.30, ADR-144, issue #1860). The library owns the driver
// PSO database; this file wraps its blob with the shared device-identity envelope and keeps the
// input bytes alive for the library's lifetime (D3D12 does not copy the input blob).

#include "d3d12_internal.hpp"
#include "pipeline_cache_blob.hpp"

#include <string>

namespace tessera::rendering::d3d12 {
namespace {

constexpr std::size_t kMaxPipelineCacheBytes = 64U * 1024U * 1024U;

} // namespace

void D3d12Device::initialize_pipeline_library() {
    ComPtr<ID3D12Device1> device1;
    if (FAILED(device_.As(&device1))) {
        return;
    }
    ComPtr<ID3D12PipelineLibrary> library;
    // An empty blob creates an empty library; old drivers/drivers without the feature leave
    // pipeline_library_ null and pipeline creation falls back to the direct state path.
    if (SUCCEEDED(device1->CreatePipelineLibrary(nullptr, 0, IID_PPV_ARGS(&library)))) {
        pipeline_library_ = std::move(library);
    }
}

rhi::DeviceIdentity D3d12Device::device_identity() const {
    rhi::DeviceIdentity identity;
    identity.backend = rhi::Backend::D3D12;
    identity.rhi_version = rhi::kRhiVersion;
    DXGI_ADAPTER_DESC1 desc{};
    if (adapter_ == nullptr || FAILED(adapter_->GetDesc1(&desc))) {
        return identity;
    }
    identity.vendor_id = desc.VendorId;
    identity.device_id = desc.DeviceId;
    // DXGI identifies an adapter by its LUID rather than a UUID; its 8 bytes fill the device UUID
    // prefix so two adapters of the same model differ.
    const std::uint64_t luid =
        (static_cast<std::uint64_t>(static_cast<std::uint32_t>(desc.AdapterLuid.HighPart)) << 32U) |
        desc.AdapterLuid.LowPart;
    for (std::size_t index = 0; index < 8; ++index) {
        identity.device_uuid[index] = static_cast<std::uint8_t>((luid >> (index * 8U)) & 0xFFU);
    }
    LARGE_INTEGER umd_version{};
    if (SUCCEEDED(adapter_->CheckInterfaceSupport(__uuidof(ID3D12Device), &umd_version))) {
        identity.driver_version = static_cast<std::uint32_t>(umd_version.LowPart);
        const auto version = static_cast<std::uint64_t>(umd_version.QuadPart);
        for (std::size_t index = 0; index < 8; ++index) {
            identity.driver_uuid[index] =
                static_cast<std::uint8_t>((version >> (index * 8U)) & 0xFFU);
        }
    }
    return identity;
}

bool D3d12Device::load_pipeline_cache(std::span<const std::uint8_t> data) {
    if (lost_.load()) {
        return false;
    }
    rhi_detail::PipelineCacheBlobView view;
    if (!rhi_detail::decode_pipeline_cache_blob(data, device_identity(), view) ||
        view.payload.empty()) {
        return false;
    }
    ComPtr<ID3D12Device1> device1;
    if (FAILED(device_.As(&device1))) {
        return false;
    }
    std::vector<std::uint8_t> blob(view.payload.begin(), view.payload.end());
    ComPtr<ID3D12PipelineLibrary> library;
    // A corrupt or mismatched library fails creation here (E_INVALIDARG,
    // D3D12_ERROR_DRIVER_VERSION_MISMATCH, D3D12_ERROR_ADAPTER_NOT_FOUND); drop it and keep the
    // current (empty) library.
    if (FAILED(device1->CreatePipelineLibrary(blob.data(), blob.size(), IID_PPV_ARGS(&library)))) {
        return false;
    }
    // The library borrows the input blob pointer; release the old library before replacing the
    // bytes it points at.
    pipeline_library_.Reset();
    pipeline_library_blob_ = std::move(blob);
    pipeline_library_ = std::move(library);
    return true;
}

std::vector<std::uint8_t> D3d12Device::pipeline_cache_data() const {
    if (lost_.load() || pipeline_library_ == nullptr) {
        return {};
    }
    const SIZE_T size = pipeline_library_->GetSerializedSize();
    if (size == 0 || size > kMaxPipelineCacheBytes) {
        return {};
    }
    std::vector<std::uint8_t> payload(size);
    if (FAILED(pipeline_library_->Serialize(payload.data(), payload.size()))) {
        return {};
    }
    return rhi_detail::encode_pipeline_cache_blob(device_identity(), payload);
}

} // namespace tessera::rendering::d3d12
