// SPDX-License-Identifier: MIT

#include "mf_color.hpp"
#include "mf_reader.hpp"

#include <algorithm>
#include <codecapi.h>
#include <mferror.h>
#include <propidl.h>

namespace tessera::platform::windows {
namespace {

using Microsoft::WRL::ComPtr;

constexpr double kTicksPerSecond = 1e7; // Media Foundation counts in 100 ns
constexpr DWORD kFirstVideo = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
constexpr DWORD kFirstAudio = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);

// The visible part of the coded picture; false when the type names none.
[[nodiscard]] bool display_area(IMFMediaType& type, MFVideoArea& area) {
    for (const GUID& key : {MF_MT_MINIMUM_DISPLAY_APERTURE, MF_MT_GEOMETRIC_APERTURE}) {
        UINT32 size = 0;
        if (SUCCEEDED(type.GetBlob(key, reinterpret_cast<UINT8*>(&area), sizeof(area), &size)) &&
            size == sizeof(area) && area.Area.cx > 0 && area.Area.cy > 0 &&
            area.OffsetX.value >= 0 && area.OffsetY.value >= 0) {
            return true;
        }
    }
    return false;
}

// What brings the picture upright. The attribute says how far the stored picture was turned
// counter-clockwise.
[[nodiscard]] rendering::gpu::QuarterTurn upright_turn(IMFMediaType& type) {
    switch (MFGetAttributeUINT32(&type, MF_MT_VIDEO_ROTATION, MFVideoRotationFormat_0)) {
    case MFVideoRotationFormat_90:
        return rendering::gpu::QuarterTurn::Cw90;
    case MFVideoRotationFormat_180:
        return rendering::gpu::QuarterTurn::Cw180;
    case MFVideoRotationFormat_270:
        return rendering::gpu::QuarterTurn::Cw270;
    default:
        return rendering::gpu::QuarterTurn::None;
    }
}

// Whether the coded samples have 10 bits.
[[nodiscard]] bool is_ten_bit(IMFMediaType& type) {
    GUID codec{};
    if (FAILED(type.GetGUID(MF_MT_SUBTYPE, &codec))) {
        return false;
    }
    const UINT32 profile = MFGetAttributeUINT32(&type, MF_MT_VIDEO_PROFILE, 0);
    const bool named = (codec == MFVideoFormat_HEVC && profile == eAVEncH265VProfile_Main_420_10) ||
                       (codec == MFVideoFormat_VP90 && profile == eAVEncVP9VProfile_420_10) ||
                       (codec == MFVideoFormat_AV1 && profile == eAVEncAV1VProfile_Main_420_10);
    // A container may not know the profile; HDR streams have 10 bits or more.
    const UINT32 transfer = color_tags(type).transfer;
    return named || (profile == 0 &&
                     (transfer == MFVideoTransFunc_2084 || transfer == MFVideoTransFunc_HLG));
}

} // namespace

bool processor_turns_pictures(IMFSourceReader& reader) {
    ComPtr<IMFSourceReaderEx> chain;
    if (FAILED(reader.QueryInterface(IID_PPV_ARGS(&chain)))) {
        return false;
    }
    ComPtr<IMFTransform> transform;
    for (DWORD i = 0; SUCCEEDED(chain->GetTransformForStream(kFirstVideo, i, nullptr, &transform));
         ++i) {
        ComPtr<IMFVideoProcessorControl> processor;
        if (SUCCEEDED(transform.As(&processor))) {
            return true;
        }
        transform.Reset();
    }
    return false;
}

std::expected<std::unique_ptr<MfReader>, HRESULT>
MfReader::open(const MfApi& api, IMFByteStream& stream, const MfReaderOptions& options) {
    ComPtr<IMFAttributes> attributes;
    HRESULT result = api.create_attributes(&attributes, 4);
    if (SUCCEEDED(result) && options.manager != nullptr) {
        result = attributes->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, options.manager);
    }
    if (SUCCEEDED(result)) {
        result = attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    }
    if (SUCCEEDED(result) && options.video_processing) {
        result = attributes->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);
    }
    auto opened = std::make_unique<MfReader>();
    opened->api_ = &api;
    if (SUCCEEDED(result)) {
        result = api.create_source_reader(&stream, attributes.Get(), &opened->reader_);
    }
    if (SUCCEEDED(result)) {
        result = opened->describe();
    }
    if (FAILED(result)) {
        return std::unexpected(result);
    }
    return opened;
}

HRESULT MfReader::describe() {
    if (const HRESULT result =
            reader_->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        FAILED(result)) {
        return result;
    }
    ComPtr<IMFMediaType> type;
    if (SUCCEEDED(reader_->GetNativeMediaType(kFirstVideo, 0, &type))) {
        describe_video(*type.Get());
    }
    type.Reset();
    if (SUCCEEDED(reader_->GetNativeMediaType(kFirstAudio, 0, &type))) {
        describe_audio(*type.Get());
    }
    if (!has_video() && !has_audio()) {
        return MF_E_UNSUPPORTED_FORMAT;
    }
    PROPVARIANT value{};
    if (SUCCEEDED(reader_->GetPresentationAttribute(
            static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &value))) {
        if (value.vt == VT_UI8) {
            info_.duration = static_cast<double>(value.uhVal.QuadPart) / kTicksPerSecond;
        }
        (void)PropVariantClear(&value);
    }
    return S_OK;
}

void MfReader::describe_video(IMFMediaType& type) {
    UINT32 width = 0;
    UINT32 height = 0;
    if (FAILED(MFGetAttributeSize(&type, MF_MT_FRAME_SIZE, &width, &height))) {
        return;
    }
    MFVideoArea area{};
    if (display_area(type, area)) {
        width = std::min(width, static_cast<UINT32>(area.Area.cx));
        height = std::min(height, static_cast<UINT32>(area.Area.cy));
    }
    turn_ = upright_turn(type);
    ten_bit_ = is_ten_bit(type);
    const bool swapped = rendering::gpu::swaps_axes(turn_);
    info_.width = static_cast<int>(swapped ? height : width);
    info_.height = static_cast<int>(swapped ? width : height);
    UINT32 numerator = 0;
    UINT32 denominator = 0;
    if (SUCCEEDED(MFGetAttributeRatio(&type, MF_MT_FRAME_RATE, &numerator, &denominator)) &&
        numerator > 0) {
        frame_duration_ = static_cast<double>(denominator) / static_cast<double>(numerator);
    }
}

void MfReader::describe_audio(IMFMediaType& type) {
    hal::AudioFormat format;
    format.sample_rate = MFGetAttributeUINT32(&type, MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
    format.channels = MFGetAttributeUINT32(&type, MF_MT_AUDIO_NUM_CHANNELS, 2);
    // The reader resamples and remixes, so an unusual source still gives something playable.
    format.sample_rate =
        std::clamp(format.sample_rate, hal::kMinAudioSampleRate, hal::kMaxAudioSampleRate);
    if (format.channels == 0 || format.channels > hal::kMaxAudioChannels) {
        format.channels = 2;
    }
    info_.audio = format;
}

HRESULT MfReader::start_video(bool deep) {
    if (deep && ten_bit_ && SUCCEEDED(decode_video_to(MFVideoFormat_P010))) {
        return S_OK;
    }
    return decode_video_to(MFVideoFormat_NV12);
}

HRESULT MfReader::decode_video_to(const GUID& format) {
    ComPtr<IMFMediaType> type;
    HRESULT result = api_->create_media_type(&type);
    if (SUCCEEDED(result)) {
        result = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    }
    if (SUCCEEDED(result)) {
        result = type->SetGUID(MF_MT_SUBTYPE, format);
    }
    if (SUCCEEDED(result)) {
        result = reader_->SetCurrentMediaType(kFirstVideo, nullptr, type.Get());
    }
    return SUCCEEDED(result) ? reader_->SetStreamSelection(kFirstVideo, TRUE) : result;
}

HRESULT MfReader::start_audio() {
    const hal::AudioFormat format = *info_.audio;
    const UINT32 block = format.channels * static_cast<UINT32>(sizeof(float));
    ComPtr<IMFMediaType> type;
    HRESULT result = api_->create_media_type(&type);
    if (SUCCEEDED(result)) {
        result = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    }
    if (SUCCEEDED(result)) {
        result = type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    }
    // Named in full: a decoder may prefer another rate than the header announced (HE-AAC), and the
    // device stream is opened with what `info()` said.
    struct Value {
        const GUID& key;
        UINT32 value;
    };
    for (const Value& entry :
         {Value{MF_MT_AUDIO_SAMPLES_PER_SECOND, format.sample_rate},
          Value{MF_MT_AUDIO_NUM_CHANNELS, format.channels}, Value{MF_MT_AUDIO_BITS_PER_SAMPLE, 32},
          Value{MF_MT_AUDIO_BLOCK_ALIGNMENT, block},
          Value{MF_MT_AUDIO_AVG_BYTES_PER_SECOND, block * format.sample_rate},
          Value{MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE}}) {
        if (SUCCEEDED(result)) {
            result = type->SetUINT32(entry.key, entry.value);
        }
    }
    if (SUCCEEDED(result)) {
        result = reader_->SetCurrentMediaType(kFirstAudio, nullptr, type.Get());
    }
    ComPtr<IMFMediaType> chosen;
    if (SUCCEEDED(result)) {
        result = reader_->GetCurrentMediaType(kFirstAudio, &chosen);
    }
    if (SUCCEEDED(result) &&
        (MFGetAttributeUINT32(chosen.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0) !=
             format.sample_rate ||
         MFGetAttributeUINT32(chosen.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0) != format.channels)) {
        result = MF_E_INVALIDMEDIATYPE;
    }
    return SUCCEEDED(result) ? reader_->SetStreamSelection(kFirstAudio, TRUE) : result;
}

HRESULT MfReader::picture_layout(PictureLayout& layout) const {
    ComPtr<IMFMediaType> type;
    HRESULT result = reader_->GetCurrentMediaType(kFirstVideo, &type);
    UINT32 width = 0;
    UINT32 height = 0;
    if (SUCCEEDED(result)) {
        result = MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height);
    }
    if (FAILED(result)) {
        return result;
    }
    layout = {};
    layout.coded_width = width;
    layout.coded_height = height;
    layout.visible_width = width;
    layout.visible_height = height;
    MFVideoArea area{};
    if (display_area(*type.Get(), area)) {
        // Chroma has half the resolution, so the copy starts on an even texel.
        layout.left = std::min<std::uint32_t>(area.OffsetX.value & ~1, width);
        layout.top = std::min<std::uint32_t>(area.OffsetY.value & ~1, height);
        layout.visible_width = std::min<std::uint32_t>(area.Area.cx, width - layout.left);
        layout.visible_height = std::min<std::uint32_t>(area.Area.cy, height - layout.top);
    }
    GUID format{};
    layout.deep = SUCCEEDED(type->GetGUID(MF_MT_SUBTYPE, &format)) && format == MFVideoFormat_P010;
    layout.stride = static_cast<std::int32_t>(
        MFGetAttributeUINT32(type.Get(), MF_MT_DEFAULT_STRIDE, width * (layout.deep ? 2U : 1U)));
    layout.turn =
        processor_turns_pictures(*reader_.Get()) ? rendering::gpu::QuarterTurn::None : turn_;
    layout.color = color_info(color_tags(*type.Get()), layout.visible_height);
    return layout.visible_width > 0 && layout.visible_height > 0 ? S_OK : MF_E_INVALIDMEDIATYPE;
}

HRESULT MfReader::seek(double position) {
    PROPVARIANT value{};
    value.vt = VT_I8;
    value.hVal.QuadPart = static_cast<LONGLONG>(std::max(0.0, position) * kTicksPerSecond);
    return reader_->SetCurrentPosition(GUID{}, value);
}

HRESULT MfReader::read(MfStream stream, MfSampleRead& read) {
    read = {};
    DWORD flags = 0;
    LONGLONG time = 0;
    const bool video = stream == MfStream::Video;
    if (const HRESULT result = reader_->ReadSample(video ? kFirstVideo : kFirstAudio, 0, nullptr,
                                                   &flags, &time, &read.sample);
        FAILED(result)) {
        return result;
    }
    if ((flags & MF_SOURCE_READERF_ERROR) != 0) {
        return E_FAIL;
    }
    read.ended = (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0;
    read.type_changed = (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0;
    read.pts = static_cast<double>(time) / kTicksPerSecond;
    LONGLONG duration = 0;
    if (read.sample != nullptr && SUCCEEDED(read.sample->GetSampleDuration(&duration))) {
        read.duration = static_cast<double>(duration) / kTicksPerSecond;
    }
    if (video && !(read.duration > 0.0)) {
        read.duration = frame_duration_;
    }
    return S_OK;
}

} // namespace tessera::platform::windows
