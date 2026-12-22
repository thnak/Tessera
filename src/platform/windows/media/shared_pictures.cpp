// SPDX-License-Identifier: MIT

#include "shared_pictures.hpp"

#include <algorithm>
#include <cstring>
#include <mferror.h>

namespace tessera::platform::windows {
namespace {

using Microsoft::WRL::ComPtr;

// The renderer finishes with a picture within a frame or two. Longer means its submission was lost.
constexpr DWORD kSlotTimeoutMs = 500;

[[nodiscard]] std::uint64_t handle_value(const UniqueHandle& handle) noexcept {
    return reinterpret_cast<std::uintptr_t>(handle.get());
}

} // namespace

bool SharedPictures::has_room() const noexcept {
    return std::any_of(slots_.begin(), slots_.end(),
                       [](const Slot& slot) { return slot.state != SlotState::Lent; });
}

bool SharedPictures::all_returned() const noexcept {
    return std::none_of(slots_.begin(), slots_.end(),
                        [](const Slot& slot) { return slot.state == SlotState::Lent; });
}

void SharedPictures::take_back(const ui::media::ReleasedFrame& frame) noexcept {
    if (frame.pool != id_ || frame.slot >= kSlots) {
        return;
    }
    Slot& slot = slots_[frame.slot];
    slot.value = std::max(slot.value, frame.fence_value);
    slot.state = SlotState::Free;
}

HRESULT SharedPictures::share(DXGI_FORMAT format, rendering::rhi::Extent2D extent,
                              ComPtr<ID3D11Texture2D>& texture, UniqueHandle& handle) const {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = extent.width;
    desc.Height = extent.height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (split_ ? D3D11_BIND_UNORDERED_ACCESS : 0U);
    desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
    ComPtr<IDXGIResource1> resource;
    HRESULT result = device_->device().CreateTexture2D(&desc, nullptr, &texture);
    if (SUCCEEDED(result)) {
        result = texture.As(&resource);
    }
    if (SUCCEEDED(result)) {
        result = resource->CreateSharedHandle(
            nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, handle.put());
    }
    return result;
}

HRESULT SharedPictures::make(Slot& slot) {
    const rendering::rhi::Extent2D extent = layout_.texture_extent();
    HRESULT result = S_OK;
    if (split_) {
        if (!splitter_) {
            PlaneSplitter splitter;
            if (result = splitter.create(device_->device(), extent, layout_.deep); FAILED(result)) {
                return result;
            }
            splitter_ = std::move(splitter);
        }
        result = share(layout_.deep ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM, extent,
                       slot.texture, slot.texture_handle);
        if (SUCCEEDED(result)) {
            result = share(layout_.deep ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM,
                           {extent.width / 2, extent.height / 2}, slot.chroma, slot.chroma_handle);
        }
        if (SUCCEEDED(result)) {
            result = device_->device().CreateUnorderedAccessView(slot.texture.Get(), nullptr,
                                                                 &slot.targets[0]);
        }
        if (SUCCEEDED(result)) {
            result = device_->device().CreateUnorderedAccessView(slot.chroma.Get(), nullptr,
                                                                 &slot.targets[1]);
        }
    } else {
        result = share(picture_format(), extent, slot.texture, slot.texture_handle);
    }
    if (SUCCEEDED(result)) {
        result =
            device_->device().CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&slot.fence));
    }
    if (SUCCEEDED(result)) {
        result =
            slot.fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, slot.fence_handle.put());
    }
    if (SUCCEEDED(result)) {
        slot.state = SlotState::Free;
    }
    return result;
}

HRESULT SharedPictures::acquire(std::uint32_t& index) {
    // A slot the GPU is done with, then a new one, then the one that will be done first. The wait
    // is on this thread and bounded: a wait queued on the GPU would hang the decoder for good when
    // the renderer's device was lost before it signalled.
    std::optional<std::uint32_t> unmade;
    std::optional<std::uint32_t> busy;
    for (std::uint32_t i = 0; i < kSlots; ++i) {
        const Slot& slot = slots_[i];
        if (slot.state == SlotState::Unmade) {
            unmade = unmade.value_or(i);
        } else if (slot.state == SlotState::Free) {
            if (slot.fence->GetCompletedValue() >= slot.value) {
                index = i;
                return S_OK;
            }
            busy = busy.value_or(i);
        }
    }
    if (unmade) {
        index = *unmade;
        return make(slots_[index]);
    }
    if (!busy) {
        return E_UNEXPECTED; // the caller asks has_room() first
    }
    index = *busy;
    const UniqueHandle done = make_event();
    if (const HRESULT result =
            slots_[index].fence->SetEventOnCompletion(slots_[index].value, done.get());
        FAILED(result)) {
        return result;
    }
    return WaitForSingleObject(done.get(), kSlotTimeoutMs) == WAIT_OBJECT_0
               ? S_OK
               : HRESULT_FROM_WIN32(ERROR_TIMEOUT);
}

HRESULT SharedPictures::write(IMFSample& sample, ui::media::VideoFrame& frame) {
    std::uint32_t index = 0;
    if (const HRESULT result = acquire(index); FAILED(result)) {
        return result;
    }
    Slot& slot = slots_[index];
    ComPtr<IMFMediaBuffer> buffer;
    if (const HRESULT result = sample.GetBufferByIndex(0, &buffer); FAILED(result)) {
        return result;
    }
    if (const HRESULT result = copy(*buffer.Get(), slot); FAILED(result)) {
        return result;
    }
    // Queued and flushed before the frame is published: once the renderer has queued its own signal
    // of the next value, Direct3D 11 refuses this lower one.
    ID3D11DeviceContext4& context = device_->context();
    if (const HRESULT result = context.Signal(slot.fence.Get(), slot.value + 1); FAILED(result)) {
        return result;
    }
    context.Flush();
    ++slot.value;
    slot.state = SlotState::Lent;

    frame.pool = id_;
    frame.slot = index;
    frame.ready_value = slot.value;
    frame.visible_width = layout_.visible_width;
    frame.visible_height = layout_.visible_height;
    frame.turn = layout_.turn;
    frame.texture.handle_type = rendering::rhi::ExternalHandleType::D3D11Texture;
    frame.texture.handle = handle_value(slot.texture_handle);
    frame.texture.fence_type = rendering::rhi::ExternalFenceType::D3D12Fence;
    frame.texture.fence_handle = handle_value(slot.fence_handle);
    frame.texture.extent = layout_.texture_extent();
    frame.texture.chroma_handle = split_ ? handle_value(slot.chroma_handle) : 0;
    frame.texture.format = layout_.deep ? rendering::rhi::ExternalTextureFormat::P010
                                        : rendering::rhi::ExternalTextureFormat::Nv12;
    frame.texture.color = layout_.color;
    return device_->removed() ? DXGI_ERROR_DEVICE_REMOVED : S_OK;
}

HRESULT SharedPictures::copy(IMFMediaBuffer& buffer, const Slot& slot) {
    ID3D11Texture2D& target = splitter_ ? splitter_->picture() : *slot.texture.Get();
    // The sessions share the context, and what a split binds must stay bound until it is drawn.
    ComPtr<ID3D11Multithread> context_lock;
    if (splitter_ && SUCCEEDED(device_->context().QueryInterface(IID_PPV_ARGS(&context_lock)))) {
        context_lock->Enter();
    }
    ComPtr<IMFDXGIBuffer> gpu;
    const HRESULT result = SUCCEEDED(buffer.QueryInterface(IID_PPV_ARGS(&gpu)))
                               ? copy_from_gpu(*gpu.Get(), target)
                               : copy_from_memory(buffer, target);
    if (SUCCEEDED(result) && splitter_) {
        splitter_->split(device_->context(), slot.targets);
    }
    if (context_lock != nullptr) {
        context_lock->Leave();
    }
    return result;
}

HRESULT SharedPictures::copy_from_gpu(IMFDXGIBuffer& buffer, ID3D11Texture2D& target) const {
    ComPtr<ID3D11Texture2D> source;
    UINT subresource = 0;
    HRESULT result = buffer.GetResource(IID_PPV_ARGS(&source));
    if (SUCCEEDED(result)) {
        result = buffer.GetSubresourceIndex(&subresource);
    }
    if (FAILED(result)) {
        return result;
    }
    D3D11_TEXTURE2D_DESC desc{};
    source->GetDesc(&desc);
    const rendering::rhi::Extent2D extent = layout_.texture_extent();
    if (desc.Format != picture_format() || layout_.left + extent.width > desc.Width ||
        layout_.top + extent.height > desc.Height) {
        return MF_E_INVALIDMEDIATYPE;
    }
    const D3D11_BOX box{
        layout_.left, layout_.top, 0, layout_.left + extent.width, layout_.top + extent.height, 1};
    device_->context().CopySubresourceRegion(&target, 0, 0, 0, 0, source.Get(), subresource, &box);
    return S_OK;
}

HRESULT SharedPictures::copy_from_memory(IMFMediaBuffer& buffer, ID3D11Texture2D& target) {
    ComPtr<IMF2DBuffer2> planar;
    if (SUCCEEDED(buffer.QueryInterface(IID_PPV_ARGS(&planar)))) {
        BYTE* first_row = nullptr;
        LONG pitch = 0;
        BYTE* start = nullptr;
        DWORD size = 0;
        HRESULT result =
            planar->Lock2DSize(MF2DBuffer_LockFlags_Read, &first_row, &pitch, &start, &size);
        if (SUCCEEDED(result)) {
            result = upload(first_row, pitch, size, target);
            (void)planar->Unlock2D();
        }
        return result;
    }
    BYTE* data = nullptr;
    DWORD size = 0;
    HRESULT result = buffer.Lock(&data, nullptr, &size);
    if (SUCCEEDED(result)) {
        const std::ptrdiff_t pitch =
            layout_.stride > 0
                ? layout_.stride
                : static_cast<std::ptrdiff_t>(layout_.coded_width) * (layout_.deep ? 2 : 1);
        result = upload(data, pitch, size, target);
        (void)buffer.Unlock();
    }
    return result;
}

HRESULT SharedPictures::upload(const std::uint8_t* first_row, std::ptrdiff_t pitch,
                               std::size_t size, ID3D11Texture2D& target) {
    const rendering::rhi::Extent2D extent = layout_.texture_extent();
    const std::size_t coded_rows = layout_.coded_height;
    const std::size_t sample = layout_.deep ? 2 : 1;
    const std::size_t left = layout_.left * sample;
    const std::size_t row_bytes = extent.width * sample; // of a luma row and of a chroma row
    // The luma rows, then the chroma rows at the same pitch.
    if (pitch < static_cast<std::ptrdiff_t>(left + row_bytes) ||
        layout_.top + extent.height > coded_rows ||
        size <
            static_cast<std::size_t>(pitch) * (coded_rows + (layout_.top + extent.height) / 2 - 1) +
                left + row_bytes) {
        return MF_E_INVALIDMEDIATYPE;
    }
    if (staging_ == nullptr) {
        D3D11_TEXTURE2D_DESC desc{};
        target.GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (const HRESULT result = device_->device().CreateTexture2D(&desc, nullptr, &staging_);
            FAILED(result)) {
            return result;
        }
    }
    ID3D11DeviceContext4& context = device_->context();
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (const HRESULT result = context.Map(staging_.Get(), 0, D3D11_MAP_WRITE, 0, &mapped);
        FAILED(result)) {
        return result;
    }
    auto* const out = static_cast<std::uint8_t*>(mapped.pData);
    for (std::size_t row = 0; row < extent.height; ++row) {
        std::memcpy(out + row * mapped.RowPitch,
                    first_row + static_cast<std::ptrdiff_t>(layout_.top + row) * pitch + left,
                    row_bytes);
    }
    for (std::size_t row = 0; row < extent.height / 2; ++row) {
        std::memcpy(out + (extent.height + row) * mapped.RowPitch,
                    first_row +
                        static_cast<std::ptrdiff_t>(coded_rows + layout_.top / 2 + row) * pitch +
                        left,
                    row_bytes);
    }
    context.Unmap(staging_.Get(), 0);
    context.CopyResource(&target, staging_.Get());
    return S_OK;
}

} // namespace tessera::platform::windows
