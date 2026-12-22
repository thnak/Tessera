// SPDX-License-Identifier: MIT

#include "d3d11_producer.hpp"
#include "tessera/testing/err_stream.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <cstring>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <stdexcept>
#include <string>
#include <wrl/client.h>

namespace tessera::testing::external {
namespace {

using Microsoft::WRL::ComPtr;

void check(HRESULT result, const char* what) {
    if (FAILED(result)) {
        throw std::runtime_error(std::string(what) + " failed, HRESULT " +
                                 std::to_string(static_cast<unsigned long>(result)));
    }
}

class Producer final : public D3d11Producer {
public:
    Producer(std::uint64_t adapter_luid, rhi::ExternalTextureFormat format, rhi::Extent2D extent,
             bool split)
        : format_(format),
          extent_(extent) {
        ComPtr<IDXGIFactory4> factory;
        check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "CreateDXGIFactory2");
        LUID luid{};
        luid.LowPart = static_cast<DWORD>(adapter_luid & 0xFFFFFFFFu);
        luid.HighPart = static_cast<LONG>(adapter_luid >> 32U);
        ComPtr<IDXGIAdapter> adapter;
        check(factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(&adapter)), "EnumAdapterByLuid");
        create_device(*adapter.Get(), device_, context_);
        create_gate(*adapter.Get());

        const bool deep = format == rhi::ExternalTextureFormat::P010;
        if (split) {
            share(picture_, extent, deep ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM);
            share(chroma_, {extent.width / 2, extent.height / 2},
                  deep ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM);
        } else {
            share(picture_, extent, dxgi_format());
        }
        check(device_->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence_)),
              "CreateFence");
        check(fence_->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &fence_handle_),
              "CreateSharedHandle(fence)");
    }
    ~Producer() override {
        for (const HANDLE handle : {picture_.handle, chroma_.handle, fence_handle_}) {
            if (handle != nullptr) {
                CloseHandle(handle);
            }
        }
    }

    [[nodiscard]] rhi::ExternalTextureDesc desc(rhi::YuvColorInfo color) const override {
        rhi::ExternalTextureDesc desc;
        desc.handle_type = rhi::ExternalHandleType::D3D11Texture;
        desc.handle = reinterpret_cast<std::uintptr_t>(picture_.handle);
        desc.chroma_handle = reinterpret_cast<std::uintptr_t>(chroma_.handle);
        desc.fence_type = rhi::ExternalFenceType::D3D12Fence;
        desc.fence_handle = reinterpret_cast<std::uintptr_t>(fence_handle_);
        desc.extent = extent_;
        desc.format = format_;
        desc.color = color;
        return desc;
    }

    void write(const Nv12Frame& frame) override {
        std::vector<std::uint8_t> luma = stored(frame.luma);
        const std::vector<std::uint8_t> chroma = stored(frame.chroma);
        const std::size_t row_bytes = luma.size() / frame.height;
        if (chroma_.texture != nullptr) {
            upload(*picture_.texture.Get(), luma, row_bytes, frame.height);
            upload(*chroma_.texture.Get(), chroma, row_bytes, frame.height / 2);
            return;
        }
        luma.insert(luma.end(), chroma.begin(), chroma.end());
        upload(*picture_.texture.Get(), luma, row_bytes, frame.height * 3 / 2);
    }
    void write_bgra(const std::vector<std::uint8_t>& texels) override {
        upload(*picture_.texture.Get(), texels, extent_.width * 4, extent_.height);
    }
    void signal(std::uint64_t value) override {
        check(context_->Signal(fence_.Get(), value), "ID3D11DeviceContext4::Signal");
        context_->Flush();
    }
    void wait(std::uint64_t value) override {
        check(context_->Wait(fence_.Get(), value), "ID3D11DeviceContext4::Wait");
    }
    void hold() override {
        check(context_->Wait(gate_.Get(), ++held_), "ID3D11DeviceContext4::Wait(gate)");
    }
    void open_gate() override {
        check(gate_context_->Signal(opener_.Get(), held_), "ID3D11DeviceContext4::Signal(gate)");
        gate_context_->Flush();
    }
    [[nodiscard]] std::uint64_t completed() const override {
        return fence_->GetCompletedValue();
    }

private:
    struct Shared {
        ComPtr<ID3D11Texture2D> texture;
        HANDLE handle = nullptr;
    };

    void share(Shared& shared, rhi::Extent2D extent, DXGI_FORMAT format) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = extent.width;
        desc.Height = extent.height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
        check(device_->CreateTexture2D(&desc, nullptr, &shared.texture), "CreateTexture2D(shared)");
        ComPtr<IDXGIResource1> resource;
        check(shared.texture.As(&resource), "IDXGIResource1");
        check(resource->CreateSharedHandle(nullptr,
                                           DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE,
                                           nullptr, &shared.handle),
              "CreateSharedHandle(texture)");
    }

    // The codes as the texture holds them: 16-bit little endian for P010, the 10-bit code (4 times
    // the 8-bit one) in the upper bits.
    [[nodiscard]] std::vector<std::uint8_t> stored(const std::vector<std::uint8_t>& codes) const {
        if (format_ != rhi::ExternalTextureFormat::P010) {
            return codes;
        }
        std::vector<std::uint8_t> out;
        out.reserve(codes.size() * 2);
        for (const std::uint8_t code : codes) {
            out.insert(out.end(), {std::uint8_t{0}, code});
        }
        return out;
    }

    static void create_device(IDXGIAdapter& adapter, ComPtr<ID3D11Device5>& device,
                              ComPtr<ID3D11DeviceContext4>& context) {
        ComPtr<ID3D11Device> base_device;
        ComPtr<ID3D11DeviceContext> base_context;
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
        check(D3D11CreateDevice(&adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                D3D11_CREATE_DEVICE_BGRA_SUPPORT, &level, 1, D3D11_SDK_VERSION,
                                &base_device, nullptr, &base_context),
              "D3D11CreateDevice");
        check(base_device.As(&device), "ID3D11Device5");
        check(base_context.As(&context), "ID3D11DeviceContext4");
    }

    // ID3D11Fence has no CPU signal, so a second device, with its own queue, opens the gate the
    // producer's queue is held at.
    void create_gate(IDXGIAdapter& adapter) {
        ComPtr<ID3D11Device5> device;
        create_device(adapter, device, gate_context_);
        check(device_->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&gate_)),
              "CreateFence(gate)");
        HANDLE handle = nullptr;
        check(gate_->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &handle),
              "CreateSharedHandle(gate)");
        const HRESULT opened = device->OpenSharedFence(handle, IID_PPV_ARGS(&opener_));
        CloseHandle(handle);
        check(opened, "OpenSharedFence(gate)");
    }

    [[nodiscard]] DXGI_FORMAT dxgi_format() const {
        switch (format_) {
        case rhi::ExternalTextureFormat::Bgra8Unorm:
            return DXGI_FORMAT_B8G8R8A8_UNORM;
        case rhi::ExternalTextureFormat::Rgba8Unorm:
            return DXGI_FORMAT_R8G8B8A8_UNORM;
        case rhi::ExternalTextureFormat::Nv12:
            return DXGI_FORMAT_NV12;
        case rhi::ExternalTextureFormat::P010:
            return DXGI_FORMAT_P010;
        }
        return DXGI_FORMAT_UNKNOWN;
    }

    // Through a fresh staging texture, whose mapped NV12 layout is the luma rows followed by the
    // chroma rows at the same pitch. The copy is queued, so a preceding wait() orders it.
    void upload(ID3D11Texture2D& target, const std::vector<std::uint8_t>& bytes,
                std::size_t row_bytes, std::size_t rows) {
        D3D11_TEXTURE2D_DESC staging{};
        target.GetDesc(&staging);
        staging.Usage = D3D11_USAGE_STAGING;
        staging.BindFlags = 0;
        staging.MiscFlags = 0;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ComPtr<ID3D11Texture2D> source;
        check(device_->CreateTexture2D(&staging, nullptr, &source), "CreateTexture2D(staging)");
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(context_->Map(source.Get(), 0, D3D11_MAP_WRITE, 0, &mapped), "Map(staging)");
        for (std::size_t row = 0; row < rows; ++row) {
            std::memcpy(static_cast<std::uint8_t*>(mapped.pData) + row * mapped.RowPitch,
                        bytes.data() + row * row_bytes, row_bytes);
        }
        context_->Unmap(source.Get(), 0);
        context_->CopyResource(&target, source.Get());
    }

    rhi::ExternalTextureFormat format_;
    rhi::Extent2D extent_;
    ComPtr<ID3D11Device5> device_;
    ComPtr<ID3D11DeviceContext4> context_;
    Shared picture_;
    Shared chroma_; // only in the split form
    ComPtr<ID3D11Fence> fence_;
    ComPtr<ID3D11DeviceContext4> gate_context_;
    ComPtr<ID3D11Fence> gate_;
    ComPtr<ID3D11Fence> opener_;
    std::uint64_t held_ = 0;
    HANDLE fence_handle_ = nullptr;
};

} // namespace

std::unique_ptr<D3d11Producer> D3d11Producer::create(std::uint64_t adapter_luid,
                                                     rhi::ExternalTextureFormat format,
                                                     rhi::Extent2D extent, bool split) {
    try {
        return std::make_unique<Producer>(adapter_luid, format, extent, split);
    } catch (const std::exception& error) {
        tessera::testing::err() << "d3d11 producer: " << error.what() << "\n";
        return nullptr;
    }
}

} // namespace tessera::testing::external
