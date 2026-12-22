// SPDX-License-Identifier: MIT

#include "decode_device.hpp"

#include <array>

namespace tessera::platform::windows {
namespace {

using Microsoft::WRL::ComPtr;

[[nodiscard]] HRESULT find_adapter(const MfApi& api, std::uint64_t luid,
                                   ComPtr<IDXGIAdapter>& adapter) {
    ComPtr<IDXGIFactory4> factory;
    if (const HRESULT result = api.create_dxgi_factory(0, IID_PPV_ARGS(&factory)); FAILED(result)) {
        return result;
    }
    LUID id{};
    id.LowPart = static_cast<DWORD>(luid & 0xFFFFFFFFU);
    id.HighPart = static_cast<LONG>(luid >> 32U);
    return factory->EnumAdapterByLuid(id, IID_PPV_ARGS(&adapter));
}

} // namespace

PictureTarget picture_target(const rendering::rhi::ExternalTextureCaps& caps) noexcept {
    // One texture when the device takes it: the split form costs a second pass over the picture.
    const bool split = !caps.nv12 && caps.nv12_split;
    return {caps.adapter_luid, split,
            caps.imports(rendering::rhi::ExternalTextureFormat::P010, split)};
}

std::expected<std::shared_ptr<DecodeDevice>, HRESULT> DecodeDevice::create(const MfApi& api,
                                                                           std::uint64_t luid) {
    ComPtr<IDXGIAdapter> adapter;
    if (luid != 0) {
        if (const HRESULT result = find_adapter(api, luid, adapter); FAILED(result)) {
            return std::unexpected(result);
        }
    }
    struct Attempt {
        D3D_DRIVER_TYPE type;
        UINT flags;
    };
    // The video flag fails on an adapter without a hardware decoder; decoding is then done on the
    // CPU and only the pictures go through this device.
    const D3D_DRIVER_TYPE own =
        adapter != nullptr ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;
    constexpr UINT kBgra = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    const std::array attempts{Attempt{own, kBgra | D3D11_CREATE_DEVICE_VIDEO_SUPPORT},
                              Attempt{own, kBgra}, Attempt{D3D_DRIVER_TYPE_WARP, kBgra}};
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    HRESULT result = E_FAIL;
    for (const Attempt& attempt : attempts) {
        if (attempt.type == D3D_DRIVER_TYPE_WARP && adapter != nullptr) {
            break; // the renderer could not open a texture of another adapter
        }
        result = api.create_d3d11_device(adapter.Get(), attempt.type, nullptr, attempt.flags,
                                         &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context);
        if (SUCCEEDED(result)) {
            break;
        }
    }
    if (FAILED(result)) {
        return std::unexpected(result);
    }
    auto made = std::make_shared<DecodeDevice>();
    made->luid_ = luid;
    ComPtr<ID3D11Multithread> multithread;
    if (SUCCEEDED(result = device.As(&made->device_)) &&
        SUCCEEDED(result = context.As(&made->context_)) &&
        SUCCEEDED(result = context.As(&multithread))) {
        multithread->SetMultithreadProtected(TRUE);
        UINT token = 0;
        result = api.create_device_manager(&token, &made->manager_);
        if (SUCCEEDED(result)) {
            result = made->manager_->ResetDevice(device.Get(), token);
        }
    }
    if (FAILED(result)) {
        return std::unexpected(result);
    }
    return made;
}

std::expected<std::shared_ptr<DecodeDevice>, HRESULT> DecodeDeviceCache::get(const MfApi& api,
                                                                             std::uint64_t luid) {
    const std::lock_guard lock(mutex_);
    if (std::shared_ptr<DecodeDevice> kept = device_.lock();
        kept != nullptr && kept->requested_luid() == luid && !kept->removed()) {
        return kept;
    }
    std::expected<std::shared_ptr<DecodeDevice>, HRESULT> made = DecodeDevice::create(api, luid);
    if (made) {
        device_ = *made;
    }
    return made;
}

} // namespace tessera::platform::windows
