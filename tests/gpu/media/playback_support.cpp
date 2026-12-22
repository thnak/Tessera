// SPDX-License-Identifier: MIT

#include "playback_support.hpp"

#include <cstddef>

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

namespace {

HANDLE handle_of(std::uint64_t value) {
    return reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(value));
}

// Appends the rows of a shared texture, `rows` of `row_bytes` each: both planes of a two-plane one.
bool append_rows(const DecodeDevice& owner, std::uint64_t shared, std::size_t row_bytes,
                 std::size_t rows, std::vector<std::uint8_t>& out) {
    ID3D11Device5& device = owner.device();
    ID3D11DeviceContext4& context = owner.context();
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device.OpenSharedResource1(handle_of(shared), IID_PPV_ARGS(&texture)))) {
        return false;
    }
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.MiscFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device.CreateTexture2D(&desc, nullptr, &staging))) {
        return false;
    }
    context.CopyResource(staging.Get(), texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context.Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return false;
    }
    const auto* const from = static_cast<const std::uint8_t*>(mapped.pData);
    for (std::size_t row = 0; row < rows; ++row) {
        out.insert(out.end(), from + row * mapped.RowPitch,
                   from + row * mapped.RowPitch + row_bytes);
    }
    context.Unmap(staging.Get(), 0);
    return true;
}

} // namespace

std::optional<Pixels> PictureReader::read(const VideoFrame& frame) {
    ComPtr<ID3D11Fence> fence;
    if (FAILED(device_->device().OpenSharedFence(handle_of(frame.texture.fence_handle),
                                                 IID_PPV_ARGS(&fence))) ||
        FAILED(device_->context().Wait(fence.Get(), frame.ready_value))) {
        return std::nullopt;
    }
    const bool deep = frame.texture.format == rendering::rhi::ExternalTextureFormat::P010;
    Pixels pixels;
    pixels.width = frame.texture.extent.width;
    pixels.height = frame.texture.extent.height;
    pixels.pitch = pixels.width;
    const std::size_t row_bytes = static_cast<std::size_t>(pixels.width) * (deep ? 2 : 1);
    const std::size_t rows = pixels.height;
    const bool split = frame.texture.chroma_handle != 0;
    if (!append_rows(*device_, frame.texture.handle, row_bytes, split ? rows : rows * 3 / 2,
                     pixels.bytes) ||
        (split &&
         !append_rows(*device_, frame.texture.chroma_handle, row_bytes, rows / 2, pixels.bytes))) {
        return std::nullopt;
    }
    if (deep) {
        pixels.deep.resize(pixels.bytes.size() / 2);
        for (std::size_t i = 0; i < pixels.deep.size(); ++i) {
            const unsigned sample = pixels.bytes[i * 2] | pixels.bytes[i * 2 + 1] << 8U;
            pixels.deep[i] = static_cast<std::uint16_t>(sample >> 6U);
            pixels.bytes[i] = pixels.bytes[i * 2 + 1];
        }
        pixels.bytes.resize(pixels.deep.size());
    }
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
