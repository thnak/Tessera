// SPDX-License-Identifier: MIT
//
// Clips that a phone held upright would write (issue #1303, Windows): the stored picture lies on
// its side and the MP4 says how to turn it. The provider must report the upright size, name the
// turn with every picture and leave the texels alone, with a hardware decoder, with a CPU decoder
// and with the video processor behind the decoder.

#include "mf_reader.hpp"
#include "playback_support.hpp"
#include "shared_pictures.hpp"
#include "test_clip.hpp"

#include <array>
#include <exception>
#include <filesystem>
#include <string>

namespace {

using namespace tessera::testing::media;
namespace gpu = tessera::rendering::gpu;
namespace windows = tessera::platform::windows;
using gpu::QuarterTurn;

constexpr std::array kTurns{QuarterTurn::None, QuarterTurn::Cw90, QuarterTurn::Cw180,
                            QuarterTurn::Cw270};

bool shows(const Pixels& pixels, QuarterTurn turn, std::uint32_t number) {
    const UprightLuma upright =
        upright_luma(pixels.bytes.data(), pixels.pitch, pixels.width, pixels.height, turn);
    return picture_number(upright.bytes.data(), upright.width, upright.width, upright.height) ==
           number;
}

// HEVC needs an extension from the store.
bool can_play(MediaProvider& provider, const std::string& clip) {
    Session session(provider, clip, PreloadMode::Auto);
    return session.opened();
}

void provider_names_the_turn(MediaProvider& provider, PictureReader& reader,
                             const std::string& clip, QuarterTurn turn, bool processed) {
    Session session(provider, clip, PreloadMode::Auto);
    if (!expect(session.opened(), "a turned clip opens")) {
        return;
    }
    const bool swapped = gpu::swaps_axes(turn);
    expect(session.outcome.info.width == (swapped ? 180 : 320) &&
               session.outcome.info.height == (swapped ? 320 : 180),
           "the size is the upright picture's");
    std::uint32_t count = 0;
    bool named = true;
    bool right_pixels = true;
    while (const std::optional<VideoFrame> frame = session.next()) {
        // Decoded as stored and turned by the renderer, or upright from the video processor.
        const bool stored = frame->visible_width == 320 && frame->visible_height == 180;
        named = named && (processed ? frame->turn == turn || frame->turn == QuarterTurn::None
                                    : stored && frame->turn == turn);
        const std::optional<Pixels> pixels = reader.read(*frame);
        right_pixels = right_pixels && pixels && shows(*pixels, frame->turn, count);
        session.give_back(*frame);
        ++count;
    }
    expect(count == 12 && named, "every picture names the turn it needs");
    expect(right_pixels, "which brings it upright");
}

// Without the Direct3D manager the decoder runs on the CPU; with `video_processing` a processor
// that can turn pictures itself sits behind it.
void reader_names_the_turn(PictureReader& reader, std::uint64_t luid, const std::string& clip,
                           QuarterTurn turn, bool hardware, bool video_processing) {
    const windows::MfApi& api = *windows::media_foundation();
    auto device = windows::DecodeDevice::create(api, luid);
    Microsoft::WRL::ComPtr<IMFByteStream> stream;
    if (!expect(device && SUCCEEDED(api.create_file(
                              MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE,
                              std::filesystem::path(clip).c_str(), &stream)),
                "the file opens")) {
        return;
    }
    auto opened = windows::MfReader::open(
        api, *stream.Get(), {hardware ? (*device)->manager() : nullptr, video_processing});
    if (!expect(opened && SUCCEEDED((*opened)->start_video()), "a decoder")) {
        return;
    }
    windows::MfSampleRead read;
    while (read.sample == nullptr && !read.ended) {
        if (!expect(SUCCEEDED((*opened)->read(windows::MfStream::Video, read)), "a read")) {
            return;
        }
    }
    windows::PictureLayout layout;
    if (!expect(read.sample != nullptr && SUCCEEDED((*opened)->picture_layout(layout)),
                "a picture")) {
        return;
    }
    windows::SharedPictures pictures(*device, 1, layout);
    VideoFrame frame;
    if (!expect(SUCCEEDED(pictures.write(*read.sample.Get(), frame)), "a texture")) {
        return;
    }
    const std::optional<Pixels> pixels = reader.read(frame);
    // The first picture has every bar dark; its flash is in the upright lower half.
    if (!expect(pixels.has_value(), "it can be read")) {
        return;
    }
    const UprightLuma upright = upright_luma(pixels->bytes.data(), pixels->pitch, pixels->width,
                                             pixels->height, frame.turn);
    const auto row = [&](std::uint32_t y) {
        return upright.bytes[static_cast<std::size_t>(y) * upright.width + upright.width / 2];
    };
    const bool ok = upright.width == (gpu::swaps_axes(turn) ? 180U : 320U) &&
                    row(upright.height / 4) < 120 && row(upright.height * 3 / 4) > 200;
    if (!expect(ok, "the turn brings the picture upright")) {
        tessera::testing::err() << "  asked " << static_cast<int>(turn) << ", named "
                                << static_cast<int>(frame.turn) << ", " << pixels->width << "x"
                                << pixels->height << (hardware ? " hardware" : " software")
                                << (video_processing ? " processed" : "") << "\n";
    }
}

// A decoder that cannot write NV12 gets the video processor behind it, and that one turns the
// pictures itself. Asking for RGB puts it there on every machine.
void a_processor_turns_the_picture(const std::string& clip, QuarterTurn turn) {
    const windows::MfApi& api = *windows::media_foundation();
    Microsoft::WRL::ComPtr<IMFByteStream> stream;
    Microsoft::WRL::ComPtr<IMFAttributes> attributes;
    Microsoft::WRL::ComPtr<IMFSourceReader> reader;
    HRESULT result =
        api.create_file(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE,
                        std::filesystem::path(clip).c_str(), &stream);
    if (SUCCEEDED(result)) {
        result = api.create_attributes(&attributes, 1);
    }
    if (SUCCEEDED(result)) {
        result = attributes->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);
    }
    if (SUCCEEDED(result)) {
        result = api.create_source_reader(stream.Get(), attributes.Get(), &reader);
    }
    for (const bool rgb : {false, true}) {
        constexpr auto kVideo = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
        Microsoft::WRL::ComPtr<IMFMediaType> type;
        UINT32 width = 0;
        UINT32 height = 0;
        if (SUCCEEDED(result)) {
            result = api.create_media_type(&type);
        }
        if (SUCCEEDED(result)) {
            result = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        }
        if (SUCCEEDED(result)) {
            result = type->SetGUID(MF_MT_SUBTYPE, rgb ? MFVideoFormat_RGB32 : MFVideoFormat_NV12);
        }
        if (SUCCEEDED(result)) {
            result = reader->SetCurrentMediaType(kVideo, nullptr, type.Get());
        }
        type.Reset();
        if (SUCCEEDED(result)) {
            result = reader->GetCurrentMediaType(kVideo, &type);
        }
        if (SUCCEEDED(result)) {
            result = MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height);
        }
        if (!expect(SUCCEEDED(result), "a plain reader")) {
            return;
        }
        expect(windows::processor_turns_pictures(*reader.Get()) == rgb,
               "the processor is noticed when it is there");
        expect((width < height) == (rgb && gpu::swaps_axes(turn)), "and it turns the picture");
    }
}

int run() {
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "tessera_media_rotation";
    std::filesystem::create_directories(folder);
    const windows::ComApartment apartment;
    int deep_clips = 0;
    for (const QuarterTurn turn : kTurns) {
        const std::string clip =
            (folder / ("turn" + std::to_string(static_cast<int>(turn)) + ".mp4")).string();
        ClipSpec spec;
        spec.turn = turn;
        spec.seconds = 0.4;
        spec.audio = false;
        const ClipResult written = write_test_clip(clip, spec);
        if (written == ClipResult::Unavailable) {
            tessera::testing::out() << "media_rotation: skipped (no Media Foundation codecs)\n";
            return 0;
        }
        if (!expect(written == ClipResult::Written, "the clip is written")) {
            return 1;
        }
        const windows::MfRuntime runtime(*windows::media_foundation());
        a_processor_turns_the_picture(clip, turn);
        const std::string deep =
            (folder / ("deep" + std::to_string(static_cast<int>(turn)) + ".mp4")).string();
        spec.ten_bit = true;
        const bool has_deep = write_test_clip(deep, spec) == ClipResult::Written;
        for (const std::uint64_t luid : adapter_luids()) {
            const std::unique_ptr<PictureReader> reader = PictureReader::create(luid);
            if (reader == nullptr) {
                continue; // an adapter without Direct3D 11.1
            }
            const auto provider = create_platform_media_provider(
                {.texture_caps = [luid] { return caps_on(luid); }, .open_url = nullptr});
            provider_names_the_turn(*provider, *reader, clip, turn, false);
            if (has_deep && can_play(*provider, deep)) {
                provider_names_the_turn(*provider, *reader, deep, turn, true);
                ++deep_clips;
            }
            for (const bool processing : {false, true}) {
                reader_names_the_turn(*reader, luid, clip, turn, false, processing);
                reader_names_the_turn(*reader, luid, clip, turn, true, processing);
            }
        }
    }
    tessera::testing::out() << "media_rotation: " << deep_clips << " runs with 10-bit HEVC\n";
    if (failures == 0) {
        tessera::testing::out() << "media_rotation: ok\n";
    }
    return failures == 0 ? 0 : 1;
}

} // namespace

int main() {
    try {
        return run();
    } catch (const std::exception& error) {
        expect(false, error.what());
        return 1;
    }
}
