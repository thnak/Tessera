// SPDX-License-Identifier: MIT

#include "mf_api.hpp"
#include "tessera/testing/err_stream.hpp"
#include "test_clip.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <mferror.h>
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

    WriterApi() {
        const HMODULE platform =
            LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const HMODULE writer =
            LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        load(create_writer, writer, "MFCreateSinkWriterFromURL");
        load(create_buffer, platform, "MFCreateMemoryBuffer");
        load(create_sample, platform, "MFCreateSample");
    }
    template<typename Function>
    static void load(Function& function, HMODULE library, const char* name) {
        if (library != nullptr) {
            function =
                reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(library, name)));
        }
    }
    [[nodiscard]] bool complete() const {
        return create_writer != nullptr && create_buffer != nullptr && create_sample != nullptr;
    }
};

class ClipWriter {
public:
    ClipWriter(const MfApi& api, const ClipSpec& spec)
        : api_(api),
          spec_(spec) {}

    // Up to the first sample: a failure here is a missing encoder.
    [[nodiscard]] HRESULT open(const std::filesystem::path& path, bool mp3) {
        HRESULT result = functions_.create_writer(path.c_str(), nullptr, nullptr, &writer_);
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
        return result;
    }

    [[nodiscard]] HRESULT add_video() {
        ComPtr<IMFMediaType> encoded;
        ComPtr<IMFMediaType> raw;
        HRESULT result = video_type(MFVideoFormat_H264, encoded);
        if (SUCCEEDED(result)) {
            result = encoded->SetUINT32(MF_MT_AVG_BITRATE,
                                        std::max(1'000'000U, spec_.width * spec_.height * 4));
        }
        if (SUCCEEDED(result)) {
            result = writer_->AddStream(encoded.Get(), &video_);
        }
        if (SUCCEEDED(result)) {
            result = video_type(MFVideoFormat_NV12, raw);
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
        return write_sample(
            video_, width * height * 3 / 2, number * kSecond / spec_.frame_rate,
            kSecond / spec_.frame_rate, [&](BYTE* out) {
                for (std::uint32_t y = 0; y < height; ++y) {
                    for (std::uint32_t x = 0; x < width; ++x) {
                        const std::uint32_t bit = x * 8 / width;
                        const bool set = ((number >> bit) & 1U) != 0;
                        out[y * width + x] = static_cast<BYTE>(y < height / 2 ? (set ? 200 : 40)
                                                                              : (flash ? 230 : 90));
                    }
                }
                BYTE* const chroma = out + static_cast<std::size_t>(width) * height;
                for (std::uint32_t i = 0; i < width * height / 2; ++i) {
                    const bool lower = i >= width * height / 4;
                    chroma[i] = static_cast<BYTE>(!lower || flash ? 128 : (i % 2 == 0 ? 170 : 90));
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
    return ClipResult::Written;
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
