// SPDX-License-Identifier: MIT
//
// One opened WASAPI render endpoint (issue #1303): the default device in shared mode, event driven,
// fed with 32-bit float in the source's own rate and channel count. The audio engine resamples and
// remixes (`AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM`), so no source fails for a format mismatch.
//
// Device thread only.

#pragma once

#include "../win32_handle.hpp"
#include "tessera/hal/audio_output.hpp"

#include <audioclient.h>
#include <cstdint>
#include <expected>
#include <memory>
#include <mmdeviceapi.h>
#include <wrl/client.h>

namespace tessera::platform::windows {

class WasapiClient {
public:
    // Opens the default endpoint, stopped. `ready` is signalled each time the device wants samples.
    // The error is the raw `HRESULT`.
    [[nodiscard]] static std::expected<std::unique_ptr<WasapiClient>, HRESULT>
    open(IMMDeviceEnumerator& enumerator, const hal::AudioFormat& format, HANDLE ready);

    // Frames the device buffer has room for, and frames it still has to play.
    [[nodiscard]] HRESULT fill_level(std::uint32_t& writable, std::uint32_t& queued) const;
    // Lets `fill(float*, frames) -> frames` write up to `frames`.
    template<typename Fill> [[nodiscard]] HRESULT write(std::uint32_t frames, Fill&& fill) {
        BYTE* data = nullptr;
        if (const HRESULT got = render_->GetBuffer(frames, &data); FAILED(got)) {
            return got;
        }
        const auto written = static_cast<std::uint32_t>(fill(reinterpret_cast<float*>(data)));
        return render_->ReleaseBuffer(written, 0);
    }
    [[nodiscard]] HRESULT start() {
        return client_->Start();
    }
    [[nodiscard]] HRESULT stop() {
        return client_->Stop();
    }
    // Drops what is buffered and restarts the position at 0. The client must be stopped.
    [[nodiscard]] HRESULT reset() {
        return client_->Reset();
    }
    // Frames played since the last reset, and the steady-clock second that was true at.
    [[nodiscard]] HRESULT position(std::uint64_t& frames, double& at) const;

private:
    Microsoft::WRL::ComPtr<IAudioClient> client_;
    Microsoft::WRL::ComPtr<IAudioRenderClient> render_;
    Microsoft::WRL::ComPtr<IAudioClock> clock_;
    std::uint64_t clock_frequency_ = 0;
    std::uint32_t buffer_frames_ = 0;
    std::uint32_t sample_rate_ = 0;
};

} // namespace tessera::platform::windows
