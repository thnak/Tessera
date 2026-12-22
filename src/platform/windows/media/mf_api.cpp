// SPDX-License-Identifier: MIT

#include "mf_api.hpp"

#include <optional>

namespace tessera::platform::windows {
namespace {

class Library {
public:
    explicit Library(const wchar_t* name) noexcept
        : module_(LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {}

    // Clears `ok` when the function is missing.
    template<typename Function>
    void load(Function& function, const char* name, bool& ok) const noexcept {
        if (module_ != nullptr) {
            function =
                reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(module_, name)));
        }
        ok = ok && function != nullptr;
    }

private:
    HMODULE module_;
};

[[nodiscard]] std::optional<MfApi> load() noexcept {
    const Library platform(L"mfplat.dll");
    const Library reader(L"mfreadwrite.dll");
    const Library d3d11(L"d3d11.dll");
    const Library dxgi(L"dxgi.dll");
    MfApi api;
    bool ok = true;
    platform.load(api.startup, "MFStartup", ok);
    platform.load(api.shutdown, "MFShutdown", ok);
    platform.load(api.create_attributes, "MFCreateAttributes", ok);
    platform.load(api.create_media_type, "MFCreateMediaType", ok);
    platform.load(api.create_file, "MFCreateFile", ok);
    platform.load(api.create_async_result, "MFCreateAsyncResult", ok);
    platform.load(api.invoke_callback, "MFInvokeCallback", ok);
    platform.load(api.create_device_manager, "MFCreateDXGIDeviceManager", ok);
    reader.load(api.create_source_reader, "MFCreateSourceReaderFromByteStream", ok);
    d3d11.load(api.create_d3d11_device, "D3D11CreateDevice", ok);
    dxgi.load(api.create_dxgi_factory, "CreateDXGIFactory2", ok);
    return ok ? std::optional(api) : std::nullopt;
}

} // namespace

const MfApi* media_foundation() noexcept {
    static const std::optional<MfApi> api = load();
    return api ? &*api : nullptr;
}

} // namespace tessera::platform::windows
