// SPDX-License-Identifier: MIT

#include "playback_support.hpp"

#include <cstring>

namespace tessera::testing::media {

using Microsoft::WRL::ComPtr;
using platform::windows::DecodeDevice;
using platform::windows::media_foundation;

std::unique_ptr<PictureReader> PictureReader::create(std::uint64_t luid) {
    auto device = DecodeDevice::create(*media_foundation(), luid);
    if (!device) {
        return nullptr;
    }
    auto reader = std::make_unique<PictureReader>();
    reader->device_ = std::move(*device);
    return reader;
}

std::optional<Pixels> PictureReader::read(const VideoFrame& frame) {
    const auto handle = [](std::uint64_t value) {
        return reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(value));
    };
    ID3D11Device5& device = device_->device();
    ID3D11DeviceContext4& context = device_->context();
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11Fence> fence;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device.OpenSharedResource1(handle(frame.texture.handle), IID_PPV_ARGS(&texture))) ||
        FAILED(device.OpenSharedFence(handle(frame.texture.fence_handle), IID_PPV_ARGS(&fence)))) {
        return std::nullopt;
    }
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.MiscFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device.CreateTexture2D(&desc, nullptr, &staging)) ||
        FAILED(context.Wait(fence.Get(), frame.ready_value))) {
        return std::nullopt;
    }
    context.CopyResource(staging.Get(), texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context.Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return std::nullopt;
    }
    Pixels pixels;
    pixels.pitch = mapped.RowPitch;
    pixels.width = desc.Width;
    pixels.height = desc.Height;
    pixels.bytes.resize(static_cast<std::size_t>(mapped.RowPitch) * desc.Height * 3 / 2);
    std::memcpy(pixels.bytes.data(), mapped.pData, pixels.bytes.size());
    context.Unmap(staging.Get(), 0);
    return pixels;
}

std::vector<std::uint64_t> adapter_luids() {
    std::vector<std::uint64_t> luids;
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(media_foundation()->create_dxgi_factory(0, IID_PPV_ARGS(&factory)))) {
        return luids;
    }
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; SUCCEEDED(factory->EnumAdapters1(i, &adapter)); ++i) {
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc))) {
            luids.push_back(
                (static_cast<std::uint64_t>(static_cast<std::uint32_t>(desc.AdapterLuid.HighPart))
                 << 32U) |
                desc.AdapterLuid.LowPart);
        }
        adapter.Reset();
    }
    return luids;
}

Session::Session(MediaProvider& from, const std::string& src, PreloadMode mode, bool with_video)
    : provider(from) {
    if (with_video) {
        outputs.video = std::make_shared<VideoFrameQueue>();
    }
    outputs.audio = std::make_shared<AudioTrack>();
    std::expected<MediaOpenOutcome, MediaError> started =
        provider.open(MediaSource{src, {}}, mode, 0.0);
    if (!started) {
        error = started.error();
        return;
    }
    handle = started->handle;
    provider.attach_outputs(handle, outputs);
}

Session::~Session() {
    if (outputs.video != nullptr) {
        outputs.video->close();
    }
    outputs.audio->close();
    if (handle != 0) {
        provider.close(handle);
    }
}

bool Session::opened() {
    if (handle == 0) {
        return false;
    }
    std::optional<std::expected<MediaOpenOutcome, MediaError>> result;
    if (!wait_until([&] { return (result = provider.poll_open(handle)).has_value(); })) {
        error = MediaError{MediaErrorCode::DecodeFailed, "the open never finished"};
        return false;
    }
    if (!*result) {
        error = result->error();
        handle = 0;
        return false;
    }
    outcome = **result;
    return true;
}

void Session::open_audio() {
    (void)outputs.audio->open(audio, *outcome.info.audio);
    outputs.audio->set_playing(true);
}

void Session::seek(double position) {
    ++epoch;
    if (outputs.video != nullptr) {
        outputs.video->begin_epoch(epoch);
    }
    outputs.audio->begin_epoch(epoch);
    (void)provider.seek(handle, position, epoch);
}

std::optional<VideoFrame> Session::next(double seconds) {
    std::optional<VideoFrame> frame;
    (void)wait_until(
        [&] {
            frame = outputs.video->pop();
            return frame.has_value() || outputs.video->ended() ||
                   provider.sample(handle, 0.0).error.has_value();
        },
        seconds);
    return frame;
}

void Session::give_back(const VideoFrame& frame, std::uint64_t fence_value) {
    outputs.video->release({frame.pool, frame.slot, std::max(fence_value, frame.ready_value)});
}

} // namespace tessera::testing::media
