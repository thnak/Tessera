// SPDX-License-Identifier: MIT
//
// The Direct3D 11 device the decoder runs on (issue #1303). It is created on the renderer's
// adapter, because a shared texture opens only on the adapter that made it, and shared by every
// session that plays at the same time.

#pragma once

#include "mf_api.hpp"
#include "tessera/rendering/rhi/external_texture.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <wrl/client.h>

namespace tessera::platform::windows {

// What the renderer's device takes: its adapter and the form of a picture
// (`rhi::ExternalTextureCaps`).
struct PictureTarget {
    std::uint64_t adapter = 0; // 0 is the default one
    bool split = false;        // the planes as two textures
    bool deep = false;         // P010 too

    [[nodiscard]] bool operator==(const PictureTarget&) const = default;
};
[[nodiscard]] PictureTarget
picture_target(const rendering::rhi::ExternalTextureCaps& caps) noexcept;

class DecodeDevice {
public:
    // `luid` 0 takes the default adapter, or the software rasterizer on a machine without a GPU.
    [[nodiscard]] static std::expected<std::shared_ptr<DecodeDevice>, HRESULT>
    create(const MfApi& api, std::uint64_t luid);

    [[nodiscard]] ID3D11Device5& device() const noexcept {
        return *device_.Get();
    }
    // Multithread-protected: every session copies through it.
    [[nodiscard]] ID3D11DeviceContext4& context() const noexcept {
        return *context_.Get();
    }
    [[nodiscard]] IMFDXGIDeviceManager* manager() const noexcept {
        return manager_.Get();
    }
    [[nodiscard]] std::uint64_t requested_luid() const noexcept {
        return luid_;
    }
    [[nodiscard]] bool removed() const noexcept {
        return device_->GetDeviceRemovedReason() != S_OK;
    }

private:
    Microsoft::WRL::ComPtr<ID3D11Device5> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext4> context_;
    Microsoft::WRL::ComPtr<IMFDXGIDeviceManager> manager_;
    std::uint64_t luid_ = 0;
};

// Keeps no device alive itself: the last session that closes frees the device. Thread-safe.
class DecodeDeviceCache {
public:
    [[nodiscard]] std::expected<std::shared_ptr<DecodeDevice>, HRESULT> get(const MfApi& api,
                                                                            std::uint64_t luid);

private:
    std::mutex mutex_;
    std::weak_ptr<DecodeDevice> device_;
};

} // namespace tessera::platform::windows
