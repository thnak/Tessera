// SPDX-License-Identifier: MIT
//
// Media Foundation, Direct3D 11 and DXGI by name (issue #1303). Windows N editions have no Media
// Foundation; linking its import libraries would keep an application from starting there. Loaded at
// run time, a missing library makes the provider unavailable with one diagnostic and an application
// that plays nothing imports nothing.

#pragma once

#include "../win32_handle.hpp"

#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

namespace tessera::platform::windows {

struct MfApi {
    decltype(&::MFStartup) startup = nullptr;
    decltype(&::MFShutdown) shutdown = nullptr;
    decltype(&::MFCreateAttributes) create_attributes = nullptr;
    decltype(&::MFCreateMediaType) create_media_type = nullptr;
    decltype(&::MFCreateFile) create_file = nullptr;
    decltype(&::MFCreateAsyncResult) create_async_result = nullptr;
    decltype(&::MFInvokeCallback) invoke_callback = nullptr;
    decltype(&::MFCreateDXGIDeviceManager) create_device_manager = nullptr;
    decltype(&::MFCreateSourceReaderFromByteStream) create_source_reader = nullptr;
    decltype(&::D3D11CreateDevice) create_d3d11_device = nullptr;
    decltype(&::CreateDXGIFactory2) create_dxgi_factory = nullptr;
};

// The loaded functions, or null when one is missing. Loads on the first call, from any thread; the
// libraries stay loaded.
[[nodiscard]] const MfApi* media_foundation() noexcept;

// Media Foundation started for the lifetime of a decode thread's body.
class MfRuntime {
public:
    explicit MfRuntime(const MfApi& api) noexcept
        : api_(api),
          result_(api.startup(MF_VERSION, MFSTARTUP_NOSOCKET)) {}
    ~MfRuntime() {
        if (SUCCEEDED(result_)) {
            (void)api_.shutdown();
        }
    }
    MfRuntime(const MfRuntime&) = delete;
    MfRuntime& operator=(const MfRuntime&) = delete;

    [[nodiscard]] HRESULT result() const noexcept {
        return result_;
    }

private:
    const MfApi& api_;
    HRESULT result_;
};

} // namespace tessera::platform::windows
