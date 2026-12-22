// SPDX-License-Identifier: MIT
//
// One `IMFSourceReader` in its synchronous mode (issue #1303): the container's description, the
// decoders and the decoded samples. Decode thread only; a read blocks it, which is what it is for.

#pragma once

#include "mf_api.hpp"
#include "shared_pictures.hpp"
#include "tessera/rendering/gpu/quarter_turn.hpp"
#include "tessera/ui/media/media_types.hpp"

#include <cstdint>
#include <optional>
#include <wrl/client.h>

namespace tessera::platform::windows {

enum class MfStream : std::uint8_t { Video, Audio };

struct MfReaderOptions {
    IMFDXGIDeviceManager* manager = nullptr; // hardware decoding; null decodes on the CPU
    // Lets the reader convert what the decoder cannot deliver as asked (10-bit video as NV12).
    bool video_processing = false;
};

struct MfSampleRead {
    Microsoft::WRL::ComPtr<IMFSample> sample; // may be null without `ended` (a gap)
    double pts = 0.0;
    double duration = 0.0; // 0 when unknown
    bool ended = false;
    bool type_changed = false;
};

// Whether a video processor sits behind the decoder of `reader`. It turns the pictures upright
// itself, and says so nowhere.
[[nodiscard]] bool processor_turns_pictures(IMFSourceReader& reader);

class MfReader {
public:
    // Reads the header of `stream`. No decoder exists before `start_*`.
    [[nodiscard]] static std::expected<std::unique_ptr<MfReader>, HRESULT>
    open(const MfApi& api, IMFByteStream& stream, const MfReaderOptions& options);

    [[nodiscard]] const ui::media::MediaInfo& info() const noexcept {
        return info_;
    }
    [[nodiscard]] bool has_video() const noexcept {
        return info_.width > 0;
    }
    [[nodiscard]] bool has_audio() const noexcept {
        return info_.audio.has_value();
    }

    // Selects the stream and creates its decoder: NV12, or P010 for a 10-bit stream when `deep`
    // pictures are wanted, or 32-bit float in `info().audio`.
    [[nodiscard]] HRESULT start_video(bool deep = false);
    [[nodiscard]] HRESULT start_audio();
    // Of the current output type; changes after a read with `type_changed`.
    [[nodiscard]] HRESULT picture_layout(PictureLayout& layout) const;

    // To the key frame at or before `position`.
    [[nodiscard]] HRESULT seek(double position);
    [[nodiscard]] HRESULT read(MfStream stream, MfSampleRead& read);

private:
    [[nodiscard]] HRESULT describe();
    void describe_video(IMFMediaType& type);
    void describe_audio(IMFMediaType& type);
    [[nodiscard]] HRESULT decode_video_to(const GUID& format);

    const MfApi* api_ = nullptr;
    Microsoft::WRL::ComPtr<IMFSourceReader> reader_;
    ui::media::MediaInfo info_;
    double frame_duration_ = 0.0;
    bool ten_bit_ = false;
    rendering::gpu::QuarterTurn turn_ = rendering::gpu::QuarterTurn::None;
};

} // namespace tessera::platform::windows
