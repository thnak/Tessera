// SPDX-License-Identifier: MIT

#include "mf_api.hpp"
#include "tessera/testing/err_stream.hpp"
#include "test_clip.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <codecapi.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mferror.h>
#include <string_view>
#include <wrl/client.h>

namespace tessera::testing::media {
namespace {

using Microsoft::WRL::ComPtr;
using platform::windows::MfApi;

constexpr LONGLONG kSecond = 10'000'000;
constexpr std::uint32_t kAudioBlock = 1024;

// What only a writer needs, so the product does not load it.
struct WriterApi {
    decltype(&::MFCreateSinkWriterFromURL) create_writer = nullptr;
    decltype(&::MFCreateMemoryBuffer) create_buffer = nullptr;
    decltype(&::MFCreateSample) create_sample = nullptr;
    decltype(&::MFCreateAttributes) create_attributes = nullptr;

    WriterApi() {
        const HMODULE platform =
            LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const HMODULE writer =
            LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        load(create_writer, writer, "MFCreateSinkWriterFromURL");
        load(create_buffer, platform, "MFCreateMemoryBuffer");
        load(create_sample, platform, "MFCreateSample");
        load(create_attributes, platform, "MFCreateAttributes");
    }
    template<typename Function>
    static void load(Function& function, HMODULE library, const char* name) {
        if (library != nullptr) {
            function =
                reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(library, name)));
        }
    }
    [[nodiscard]] bool complete() const {
        return create_writer != nullptr && create_buffer != nullptr && create_sample != nullptr &&
               create_attributes != nullptr;
    }
};

struct Texel {
    std::uint32_t x = 0;
    std::uint32_t y = 0;
};

// Where the texel (x, y) of a stored `width` x `height` plane is in the upright picture.
[[nodiscard]] Texel upright_texel(std::uint32_t x, std::uint32_t y, std::uint32_t width,
                                  std::uint32_t height, rendering::gpu::QuarterTurn turn) {
    switch (turn) {
    case rendering::gpu::QuarterTurn::Cw90:
        return {height - 1 - y, x};
    case rendering::gpu::QuarterTurn::Cw180:
        return {width - 1 - x, height - 1 - y};
    case rendering::gpu::QuarterTurn::Cw270:
        return {y, width - 1 - x};
    case rendering::gpu::QuarterTurn::None:
        break;
    }
    return {x, y};
}

// Writes the display matrix of ISO/IEC 14496-12 section 8.3 into the track header of the only video
// track, as a phone does. The system's writer has its own way to set it, which would test the
// reader against the same library.
[[nodiscard]] bool write_display_matrix(const std::filesystem::path& path, const ClipSpec& spec) {
    std::ifstream in(path, std::ios::binary);
    std::string file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    const auto number = [&file](std::size_t at) {
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            value = value << 8U | static_cast<std::uint8_t>(file[at + i]);
        }
        return value;
    };
    constexpr std::uint32_t kOne = 0x10000; // 16.16
    constexpr std::uint32_t kMinusOne = 0xFFFF0000;
    const std::uint32_t width = spec.width * kOne;
    const std::uint32_t height = spec.height * kOne;
    // a b u, c d v, x y w: a stored (p, q) is shown at (a p + c q + x, b p + d q + y).
    std::array<std::uint32_t, 9> matrix{kOne, 0, 0, 0, kOne, 0, 0, 0, 0x40000000};
    switch (spec.turn) {
    case rendering::gpu::QuarterTurn::Cw90:
        matrix = {0, kOne, 0, kMinusOne, 0, 0, height, 0, 0x40000000};
        break;
    case rendering::gpu::QuarterTurn::Cw180:
        matrix = {kMinusOne, 0, 0, 0, kMinusOne, 0, width, height, 0x40000000};
        break;
    case rendering::gpu::QuarterTurn::Cw270:
        matrix = {0, kMinusOne, 0, kOne, 0, 0, 0, width, 0x40000000};
        break;
    case rendering::gpu::QuarterTurn::None:
        break;
    }
    constexpr std::string_view kHeader = "tkhd";
    for (std::size_t box = file.find(kHeader); box != std::string::npos;
         box = file.find(kHeader, box + 1)) {
        const std::size_t body = box + kHeader.size();
        const std::size_t at = body + (file[body] == 1 ? 52 : 40); // 64-bit times in version 1
        if (at + 44 > file.size() || number(at + 36) != width) {
            continue; // the sound track has no size
        }
        for (std::size_t i = 0; i < matrix.size() * 4; ++i) {
            file[at + i] = static_cast<char>(matrix[i / 4] >> (24 - 8 * (i % 4)));
        }
        std::ofstream(path, std::ios::binary | std::ios::trunc) << file;
        return true;
    }
    return false;
}

class ClipWriter {
public:
    ClipWriter(const MfApi& api, const ClipSpec& spec)
        : api_(api),
          spec_(spec) {}

    // Up to the first sample: a failure here is a missing encoder.
    [[nodiscard]] HRESULT open(const std::filesystem::path& path, bool mp3) {
        ComPtr<IMFAttributes> attributes;
        HRESULT result = functions_.create_attributes(&attributes, 1);
        if (SUCCEEDED(result)) {
            result = attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, spec_.ten_bit);
        }
        if (SUCCEEDED(result)) {
            result = functions_.create_writer(path.c_str(), nullptr, attributes.Get(), &writer_);
        }
        if (SUCCEEDED(result) && spec_.video) {
            result = add_video();
        }
        if (SUCCEEDED(result) && spec_.audio) {
            result = add_audio(mp3);
        }
        return SUCCEEDED(result) ? writer_->BeginWriting() : result;
    }

    [[nodiscard]] HRESULT write() {
        const auto pictures =
            static_cast<std::uint32_t>(std::lround(spec_.seconds * spec_.frame_rate));
        const auto frames =
            static_cast<std::uint64_t>(std::llround(spec_.seconds * kClipSampleRate));
        std::uint32_t picture = 0;
        std::uint64_t frame = 0;
        HRESULT result = S_OK;
        // Interleaved by time, as a real muxer does.
        while (SUCCEEDED(result) &&
               ((spec_.video && picture < pictures) || (spec_.audio && frame < frames))) {
            const double picture_time = static_cast<double>(picture) / spec_.frame_rate;
            const double sound_time = static_cast<double>(frame) / kClipSampleRate;
            const bool video = spec_.video && picture < pictures &&
                               (!spec_.audio || frame >= frames || picture_time <= sound_time);
            if (video) {
                result = write_picture(picture++);
            } else {
                const auto count = static_cast<std::uint32_t>(
                    std::min<std::uint64_t>(kAudioBlock, frames - frame));
                result = write_sound(frame, count);
                frame += count;
            }
        }
        return SUCCEEDED(result) ? writer_->Finalize() : result;
    }
    [[nodiscard]] bool available() const {
        return functions_.complete();
    }

private:
    [[nodiscard]] HRESULT video_type(const GUID& subtype, ComPtr<IMFMediaType>& type) const {
        HRESULT result = api_.create_media_type(&type);
        if (SUCCEEDED(result)) {
            result = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        }
        if (SUCCEEDED(result)) {
            result = type->SetGUID(MF_MT_SUBTYPE, subtype);
        }
        if (SUCCEEDED(result)) {
            result = MFSetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, spec_.width, spec_.height);
        }
        if (SUCCEEDED(result)) {
            result = MFSetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, spec_.frame_rate, 1);
        }
        if (SUCCEEDED(result)) {
            result = MFSetAttributeRatio(type.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        }
        if (SUCCEEDED(result)) {
            result = type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        }
        struct Tag {
            const GUID& key;
            UINT32 value;
        };
        for (const Tag& tag : {Tag{MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT2020},
                               Tag{MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_2084},
                               Tag{MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT2020_10},
                               Tag{MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235}}) {
            if (SUCCEEDED(result) && spec_.pq) {
                result = type->SetUINT32(tag.key, tag.value);
            }
        }
        return result;
    }

    [[nodiscard]] HRESULT add_video() {
        ComPtr<IMFMediaType> encoded;
        ComPtr<IMFMediaType> raw;
        HRESULT result =
            video_type(spec_.ten_bit ? MFVideoFormat_HEVC : MFVideoFormat_H264, encoded);
        if (SUCCEEDED(result) && spec_.ten_bit) {
            result = encoded->SetUINT32(MF_MT_VIDEO_PROFILE, eAVEncH265VProfile_Main_420_10);
        }
        if (SUCCEEDED(result)) {
            result = encoded->SetUINT32(MF_MT_AVG_BITRATE,
                                        std::max(1'000'000U, spec_.width * spec_.height * 4));
        }
        if (SUCCEEDED(result)) {
            result = writer_->AddStream(encoded.Get(), &video_);
        }
        if (SUCCEEDED(result)) {
            result = video_type(spec_.ten_bit ? MFVideoFormat_P010 : MFVideoFormat_NV12, raw);
        }
        return SUCCEEDED(result) ? writer_->SetInputMediaType(video_, raw.Get(), nullptr) : result;
    }

    [[nodiscard]] HRESULT audio_type(const GUID& subtype, ComPtr<IMFMediaType>& type) const {
        HRESULT result = api_.create_media_type(&type);
        if (SUCCEEDED(result)) {
            result = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        }
        if (SUCCEEDED(result)) {
            result = type->SetGUID(MF_MT_SUBTYPE, subtype);
        }
        if (SUCCEEDED(result)) {
            result = type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kClipSampleRate);
        }
        if (SUCCEEDED(result)) {
            result = type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        }
        return result;
    }

    [[nodiscard]] HRESULT add_audio(bool mp3) {
        ComPtr<IMFMediaType> encoded;
        ComPtr<IMFMediaType> raw;
        HRESULT result = audio_type(mp3 ? MFAudioFormat_MP3 : MFAudioFormat_AAC, encoded);
        if (SUCCEEDED(result) && !mp3) {
            result = encoded->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        }
        if (SUCCEEDED(result)) {
            result = encoded->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 16000); // 128 kbit/s
        }
        if (SUCCEEDED(result) && mp3) {
            result = encoded->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 1);
        }
        if (SUCCEEDED(result)) {
            result = writer_->AddStream(encoded.Get(), &audio_);
        }
        if (SUCCEEDED(result)) {
            result = audio_type(MFAudioFormat_PCM, raw);
        }
        if (SUCCEEDED(result)) {
            result = raw->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        }
        if (SUCCEEDED(result)) {
            result = raw->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        }
        if (SUCCEEDED(result)) {
            result = raw->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kClipSampleRate * 4);
        }
        return SUCCEEDED(result) ? writer_->SetInputMediaType(audio_, raw.Get(), nullptr) : result;
    }

    template<typename Fill>
    [[nodiscard]] HRESULT write_sample(DWORD stream, DWORD bytes, LONGLONG at, LONGLONG duration,
                                       Fill&& fill) {
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMFSample> sample;
        BYTE* data = nullptr;
        HRESULT result = functions_.create_buffer(bytes, &buffer);
        if (SUCCEEDED(result)) {
            result = buffer->Lock(&data, nullptr, nullptr);
        }
        if (SUCCEEDED(result)) {
            fill(data);
            (void)buffer->Unlock();
            result = buffer->SetCurrentLength(bytes);
        }
        if (SUCCEEDED(result)) {
            result = functions_.create_sample(&sample);
        }
        if (SUCCEEDED(result)) {
            result = sample->AddBuffer(buffer.Get());
        }
        if (SUCCEEDED(result)) {
            result = sample->SetSampleTime(at);
        }
        if (SUCCEEDED(result)) {
            result = sample->SetSampleDuration(duration);
        }
        return SUCCEEDED(result) ? writer_->WriteSample(stream, sample.Get()) : result;
    }

    [[nodiscard]] HRESULT write_picture(std::uint32_t number) {
        const std::uint32_t width = spec_.width;
        const std::uint32_t height = spec_.height;
        const double at = static_cast<double>(number) / spec_.frame_rate;
        const bool flash = at - std::floor(at + 1e-9) < kBeepSeconds - 1e-9;
        const bool swapped = rendering::gpu::swaps_axes(spec_.turn);
        const std::uint32_t across = swapped ? height : width; // of the upright picture
        const std::uint32_t down = swapped ? width : height;
        const std::uint32_t bytes = width * height * 3 / 2;
        return write_sample(
            video_, spec_.ten_bit ? bytes * 2 : bytes, number * kSecond / spec_.frame_rate,
            kSecond / spec_.frame_rate, [&](BYTE* out) {
                for (std::uint32_t y = 0; y < height; ++y) {
                    for (std::uint32_t x = 0; x < width; ++x) {
                        const Texel at = upright_texel(x, y, width, height, spec_.turn);
                        const std::uint32_t bit = at.x * 8 / across;
                        const bool set = ((number >> bit) & 1U) != 0;
                        out[y * width + x] = static_cast<BYTE>(
                            at.y < down / 2 ? (set ? 200 : 40) : (flash ? 230 : 90));
                    }
                }
                BYTE* const chroma = out + static_cast<std::size_t>(width) * height;
                for (std::uint32_t i = 0; i < width * height / 2; ++i) {
                    const Texel at =
                        upright_texel(i % width / 2, i / width, width / 2, height / 2, spec_.turn);
                    const bool lower = at.y >= down / 4;
                    chroma[i] = static_cast<BYTE>(!lower || flash ? 128 : (i % 2 == 0 ? 170 : 90));
                }
                // P010 has 16 bits per sample, the value in the upper ones.
                for (std::uint32_t i = spec_.ten_bit ? bytes : 0; i-- > 0;) {
                    out[i * 2 + 1] = out[i];
                    out[i * 2] = 0;
                }
            });
    }

    [[nodiscard]] HRESULT write_sound(std::uint64_t first, std::uint32_t count) {
        const auto ticks = [](std::uint64_t frame) {
            return static_cast<LONGLONG>(frame * kSecond / kClipSampleRate);
        };
        return write_sample(
            audio_, count * 4, ticks(first), ticks(first + count) - ticks(first), [&](BYTE* out) {
                for (std::uint32_t i = 0; i < count; ++i) {
                    const double at = static_cast<double>(first + i) / kClipSampleRate;
                    const bool beep = at - std::floor(at) < kBeepSeconds;
                    const double value =
                        beep ? 0.25 * std::sin(2.0 * 3.14159265358979 * 1000.0 * at) : 0.0;
                    const auto sample = static_cast<std::int16_t>(value * 32767.0);
                    std::memcpy(out + i * 4, &sample, 2);
                    std::memcpy(out + i * 4 + 2, &sample, 2);
                }
            });
    }

    const MfApi& api_;
    ClipSpec spec_;
    WriterApi functions_;
    ComPtr<IMFSinkWriter> writer_;
    DWORD video_ = 0;
    DWORD audio_ = 0;
};

} // namespace

ClipResult write_test_clip(const std::string& path, const ClipSpec& spec) {
    const MfApi* const api = platform::windows::media_foundation();
    if (api == nullptr) {
        tessera::testing::err() << "test clip: no Media Foundation\n";
        return ClipResult::Unavailable;
    }
    const platform::windows::ComApartment apartment;
    const platform::windows::MfRuntime runtime(*api);
    ClipWriter writer(*api, spec);
    if (FAILED(runtime.result()) || !writer.available()) {
        return ClipResult::Unavailable;
    }
    const std::filesystem::path file(path);
    if (const HRESULT result = writer.open(file, file.extension() == ".mp3"); FAILED(result)) {
        tessera::testing::err() << "test clip: no encoder, HRESULT "
                                << static_cast<unsigned long>(result) << "\n";
        return ClipResult::Unavailable;
    }
    if (const HRESULT result = writer.write(); FAILED(result)) {
        tessera::testing::err() << "test clip: writing failed, HRESULT "
                                << static_cast<unsigned long>(result) << "\n";
        return ClipResult::Failed;
    }
    if (spec.turn != rendering::gpu::QuarterTurn::None && !write_display_matrix(file, spec)) {
        tessera::testing::err() << "test clip: no video track header to turn\n";
        return ClipResult::Failed;
    }
    return ClipResult::Written;
}

UprightLuma upright_luma(const std::uint8_t* luma, std::size_t pitch, std::uint32_t width,
                         std::uint32_t height, rendering::gpu::QuarterTurn turn) {
    const bool swapped = rendering::gpu::swaps_axes(turn);
    UprightLuma out{std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height),
                    swapped ? height : width, swapped ? width : height};
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const Texel at = upright_texel(x, y, width, height, turn);
            out.bytes[static_cast<std::size_t>(at.y) * out.width + at.x] = luma[y * pitch + x];
        }
    }
    return out;
}

std::uint32_t picture_number(const std::uint8_t* luma, std::size_t pitch, std::uint32_t width,
                             std::uint32_t height) {
    std::uint32_t number = 0;
    for (std::uint32_t bit = 0; bit < 8; ++bit) {
        const std::uint32_t x = (bit * 2 + 1) * width / 16;
        if (luma[(height / 4) * pitch + x] > 120) {
            number |= 1U << bit;
        }
    }
    return number;
}

} // namespace tessera::testing::media
