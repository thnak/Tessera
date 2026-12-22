// SPDX-License-Identifier: MIT

#include "wasapi_client.hpp"

// The KSDATAFORMAT and speaker constants need ks.h first.
#include <ks.h>
#include <ksmedia.h>
#include <mmreg.h>

namespace tessera::platform::windows {
namespace {

// The device buffer, in 100 ns units: long enough that a busy machine does not break the sound up,
// short enough that a pause or a volume change is immediate.
constexpr REFERENCE_TIME kDeviceBuffer = 400'000;

// The channel order of a decoder's PCM (FL FR FC LFE BL BR SL SR) as a speaker mask.
[[nodiscard]] DWORD speaker_mask(std::uint32_t channels) noexcept {
    switch (channels) {
    case 1:
        return KSAUDIO_SPEAKER_MONO;
    case 2:
        return KSAUDIO_SPEAKER_STEREO;
    case 3:
        return KSAUDIO_SPEAKER_STEREO | SPEAKER_FRONT_CENTER;
    case 4:
        return KSAUDIO_SPEAKER_QUAD;
    case 5:
        return KSAUDIO_SPEAKER_QUAD | SPEAKER_FRONT_CENTER;
    case 6:
        return KSAUDIO_SPEAKER_5POINT1;
    case 7:
        return KSAUDIO_SPEAKER_5POINT1 | SPEAKER_BACK_CENTER;
    case 8:
        return KSAUDIO_SPEAKER_7POINT1_SURROUND;
    default:
        return 0;
    }
}

} // namespace

std::expected<std::unique_ptr<WasapiClient>, HRESULT>
WasapiClient::open(IMMDeviceEnumerator& enumerator, const hal::AudioFormat& format, HANDLE ready) {
    auto opened = std::make_unique<WasapiClient>();
    Microsoft::WRL::ComPtr<IMMDevice> endpoint;
    HRESULT result = enumerator.GetDefaultAudioEndpoint(eRender, eConsole, &endpoint);
    if (SUCCEEDED(result)) {
        result = endpoint->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(opened->client_.GetAddressOf()));
    }
    if (FAILED(result)) {
        return std::unexpected(result);
    }
    WAVEFORMATEXTENSIBLE wave{};
    wave.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    wave.Format.nChannels = static_cast<WORD>(format.channels);
    wave.Format.nSamplesPerSec = format.sample_rate;
    wave.Format.wBitsPerSample = 32;
    wave.Format.nBlockAlign = static_cast<WORD>(format.channels * sizeof(float));
    wave.Format.nAvgBytesPerSec = format.sample_rate * wave.Format.nBlockAlign;
    wave.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    wave.Samples.wValidBitsPerSample = 32;
    wave.dwChannelMask = speaker_mask(format.channels);
    wave.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    result = opened->client_->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                         AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                                             AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                             AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                         kDeviceBuffer, 0, &wave.Format, nullptr);
    if (SUCCEEDED(result)) {
        result = opened->client_->SetEventHandle(ready);
    }
    if (SUCCEEDED(result)) {
        result = opened->client_->GetBufferSize(&opened->buffer_frames_);
    }
    if (SUCCEEDED(result)) {
        result = opened->client_->GetService(IID_PPV_ARGS(&opened->render_));
    }
    if (SUCCEEDED(result)) {
        result = opened->client_->GetService(IID_PPV_ARGS(&opened->clock_));
    }
    if (SUCCEEDED(result)) {
        result = opened->clock_->GetFrequency(&opened->clock_frequency_);
    }
    if (FAILED(result)) {
        return std::unexpected(result);
    }
    if (opened->clock_frequency_ == 0) {
        return std::unexpected(E_UNEXPECTED);
    }
    opened->sample_rate_ = format.sample_rate;
    return opened;
}

HRESULT WasapiClient::fill_level(std::uint32_t& writable, std::uint32_t& queued) const {
    UINT32 padding = 0;
    const HRESULT result = client_->GetCurrentPadding(&padding);
    queued = padding;
    writable = SUCCEEDED(result) && padding < buffer_frames_ ? buffer_frames_ - padding : 0;
    return result;
}

HRESULT WasapiClient::position(std::uint64_t& frames, double& at) const {
    UINT64 units = 0;
    UINT64 counter = 0;
    const HRESULT result = clock_->GetPosition(&units, &counter);
    if (SUCCEEDED(result)) {
        // Split, so a long stream does not overflow the multiplication.
        frames = units / clock_frequency_ * sample_rate_ +
                 units % clock_frequency_ * sample_rate_ / clock_frequency_;
        // The performance counter in 100 ns units, which is what std::chrono::steady_clock reads.
        at = static_cast<double>(counter) * 1e-7;
    }
    return result;
}

} // namespace tessera::platform::windows
