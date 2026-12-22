// SPDX-License-Identifier: MIT
//
// The Media Foundation provider with a real clip (issue #1303, Windows): every picture arrives
// once, in order, at its time and with the right pixels; the sound is where the picture says it is;
// a seek, the end, a trim, a change of the adapter and broken sources behave. The test is the
// player, so nothing depends on how fast the machine is.
//
// Skips where Windows has no Media Foundation or no H.264 encoder to make the clip with.

#include "mf_color.hpp"
#include "mf_reader.hpp"
#include "playback_support.hpp"
#include "shared_pictures.hpp"
#include "test_clip.hpp"

#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>

namespace {

using namespace tessera::testing::media;

struct Files {
    std::filesystem::path folder;
    std::string clip;
    std::string large;
    std::string music;
    std::string garbage;
};

bool close_to(double a, double b, double tolerance) {
    return std::fabs(a - b) <= tolerance;
}

std::uint32_t number_of(const Pixels& pixels) {
    return picture_number(pixels.bytes.data(), pixels.pitch, pixels.width, pixels.height);
}

// The first moment louder than the codec's noise, in source seconds after `from`.
double sound_starts(Recording& recording, double from) {
    const std::lock_guard lock(recording.mutex);
    const double rate = recording.format.sample_rate;
    const std::size_t channels = recording.format.channels;
    for (auto frame = static_cast<std::size_t>(from * rate);
         frame * channels < recording.samples.size(); ++frame) {
        if (std::fabs(recording.samples[frame * channels]) > 0.05f) {
            return static_cast<double>(frame) / rate;
        }
    }
    return -1.0;
}

void plays_every_picture(MediaProvider& provider, PictureReader& reader, const std::string& clip) {
    Session session(provider, clip, PreloadMode::Auto);
    if (!expect(session.opened(), "the clip opens")) {
        tessera::testing::err() << session.error->message << "\n";
        return;
    }
    const MediaInfo& info = session.outcome.info;
    expect(info.width == 320 && info.height == 180 && close_to(info.duration, 3.0, 0.1) &&
               info.audio && info.audio->sample_rate == kClipSampleRate &&
               info.audio->channels == 2,
           "the header describes the clip");
    expect(session.outcome.decoder_created && session.outcome.first_frame_decoded,
           "preload auto decodes the first picture");
    session.open_audio();

    std::uint32_t count = 0;
    std::set<std::uint32_t> slots;
    bool in_order = true;
    bool right_pixels = true;
    while (const std::optional<VideoFrame> frame = session.next()) {
        in_order = in_order && close_to(frame->pts, count / 30.0, 0.002);
        if (const std::optional<Pixels> pixels = reader.read(*frame)) {
            right_pixels = right_pixels && number_of(*pixels) == count;
        } else {
            right_pixels = false;
        }
        slots.insert(frame->slot);
        session.give_back(*frame);
        ++count;
    }
    tessera::testing::out() << "media_foundation: " << count << " pictures, " << slots.size()
                            << " textures\n";
    expect(count == 90, "every picture arrives");
    expect(in_order, "each at its time");
    expect(right_pixels, "and with its own pixels");
    expect(slots.size() <= 8, "the textures are used over and over");
    expect(session.outputs.video->ended(), "the end is reported");

    expect(wait_until([&] {
               const std::lock_guard lock(session.audio.recording->mutex);
               return session.audio.recording->samples.size() >= 2 * 2.95 * kClipSampleRate;
           }),
           "all the sound arrives");
    const double beep = sound_starts(*session.audio.recording, 0.5);
    tessera::testing::out() << "media_foundation: the beep of second 1 starts at " << beep << "\n";
    expect(close_to(beep, 1.0, 0.03), "the sound is where the picture says it is");
}

void seeks(MediaProvider& provider, PictureReader& reader, const std::string& clip) {
    Session session(provider, clip, PreloadMode::Metadata);
    if (!expect(session.opened(), "the clip opens for its header")) {
        return;
    }
    expect(!session.outcome.decoder_created && session.outputs.video->size() == 0,
           "preload metadata creates no decoder");
    expect(provider.start_decoding(session.handle).has_value(), "start decoding");
    session.open_audio();
    const auto shows = [&](double position, std::uint32_t number, std::string_view what) {
        session.seek(position);
        const std::optional<VideoFrame> frame = session.next();
        const std::optional<Pixels> pixels = frame ? reader.read(*frame) : std::nullopt;
        if (!expect(pixels && number_of(*pixels) == number && frame->epoch == session.epoch,
                    what)) {
            tessera::testing::err()
                << "  at " << position << " got " << (pixels ? number_of(*pixels) : 999U) << "\n";
        }
        if (frame) {
            session.give_back(*frame);
        }
    };
    shows(2.0 + 0.4 / 30.0, 60, "a seek forward lands on the picture of that moment");
    shows(0.5, 15, "and back");
    shows(0.0, 0, "and to the start");
    shows(3.0, 89, "a seek to the end shows the last picture");
    // Ten at once, as a dragged slider sends them: the last one counts.
    for (int i = 0; i < 9; ++i) {
        session.seek(0.2 * i);
    }
    shows(1.0, 30, "only the last of many seeks counts");

    expect(wait_until([&] { return sound_starts(*session.audio.recording, 0.0) >= 0.0; }),
           "the sound of the new position arrives");
    expect(close_to(sound_starts(*session.audio.recording, 0.0), 0.0, 0.03),
           "and starts exactly there");

    // Back to the header state, then on from another position.
    provider.trim_prefetch(session.handle);
    session.seek(1.5);
    expect(!wait_until([&] { return session.outputs.video->size() > 0; }, 0.3),
           "a trimmed session decodes nothing");
    expect(provider.start_decoding(session.handle).has_value(), "start again");
    const std::optional<VideoFrame> again = session.next();
    expect(again && close_to(again->pts, 1.5, 0.002), "it goes on where it was asked to");
}

// The renderer's device is lost with every picture it had in flight: no fence is ever signalled.
void survives_a_renderer_that_forgets(MediaProvider& provider, const std::string& clip) {
    Session session(provider, clip, PreloadMode::Auto);
    if (!expect(session.opened(), "open")) {
        return;
    }
    std::set<std::uint64_t> pools;
    std::uint32_t count = 0;
    while (const std::optional<VideoFrame> frame = session.next()) {
        pools.insert(frame->pool);
        session.give_back(*frame, count < 8 ? frame->ready_value + 1 : 0);
        ++count;
    }
    expect(count == 90 && pools.size() == 2, "a pool that never comes back is replaced");
}

void follows_the_adapter(const std::vector<std::uint64_t>& adapters, const std::string& clip) {
    if (adapters.size() < 2) {
        return;
    }
    std::uint64_t current = adapters[0];
    const auto provider = create_platform_media_provider(
        {.texture_caps = [&current] { return caps_on(current); }, .open_url = nullptr});
    Session session(*provider, clip, PreloadMode::Auto);
    if (!expect(session.opened(), "open on the first adapter")) {
        return;
    }
    std::set<std::uint64_t> pools;
    std::uint32_t count = 0;
    bool in_order = true;
    bool right_pixels = true;
    std::unique_ptr<PictureReader> reader = PictureReader::create(current);
    std::uint64_t first_pool = 0;
    while (const std::optional<VideoFrame> frame = session.next()) {
        if (count == 20) {
            first_pool = frame->pool;
            current = adapters[1];
            (void)provider->sample(session.handle, 0.0);
        }
        // Pictures of the first adapter may still be in the queue; the pool tells them apart.
        if (first_pool != 0 && frame->pool != first_pool && pools.size() == 1) {
            reader = PictureReader::create(current);
        }
        pools.insert(frame->pool);
        in_order = in_order && close_to(frame->pts, count / 30.0, 0.002);
        const std::optional<Pixels> pixels = reader ? reader->read(*frame) : std::nullopt;
        right_pixels = right_pixels && pixels && number_of(*pixels) == count;
        session.give_back(*frame);
        ++count;
    }
    expect(pools.size() == 2, "a new adapter gets a new pool");
    expect(count == 90 && in_order && right_pixels, "and no picture is lost or shown twice");
}

void crops_the_padding(MediaProvider& provider, PictureReader& reader, const std::string& large) {
    Session session(provider, large, PreloadMode::Auto);
    if (!expect(session.opened(), "a 1080p clip opens")) {
        return;
    }
    const std::optional<VideoFrame> frame = session.next();
    expect(frame && frame->visible_width == 1920 && frame->visible_height == 1080 &&
               frame->texture.extent.width == 1920 && frame->texture.extent.height == 1080 &&
               frame->texture.color.matrix == tessera::rendering::rhi::YuvMatrix::Bt709,
           "the texture has no padding and the untagged stream is BT.709");
    const std::optional<Pixels> pixels = frame ? reader.read(*frame) : std::nullopt;
    if (expect(pixels.has_value(), "it can be read")) {
        // The lower half of the first picture is white; the last row must be picture, not padding.
        expect(pixels->bytes[pixels->pitch * 1079 + 960] > 200, "the last row is picture");
    }
}

// A machine whose decoder leaves the pictures in system memory: the same clip read without the
// Direct3D manager, then uploaded into the shared textures.
void uploads_from_memory(PictureReader& reader, std::uint64_t luid, const Files& files,
                         bool split) {
    namespace windows = tessera::platform::windows;
    const windows::MfApi& api = *windows::media_foundation();
    const windows::ComApartment apartment;
    const windows::MfRuntime runtime(api);
    auto device = windows::DecodeDevice::create(api, luid);
    for (const std::string& path : {files.clip, files.large}) {
        Microsoft::WRL::ComPtr<IMFByteStream> stream;
        if (!expect(device && SUCCEEDED(api.create_file(
                                  MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST,
                                  MF_FILEFLAGS_NONE, std::filesystem::path(path).c_str(), &stream)),
                    "the file opens")) {
            return;
        }
        auto opened = windows::MfReader::open(api, *stream.Get(), {});
        if (!expect(opened && SUCCEEDED((*opened)->start_video()), "a decoder on the CPU")) {
            return;
        }
        std::unique_ptr<windows::SharedPictures> pictures;
        std::uint32_t count = 0;
        bool right_pixels = true;
        for (windows::MfSampleRead read; count < 12 && !read.ended;) {
            if (!expect(SUCCEEDED((*opened)->read(windows::MfStream::Video, read)), "a read")) {
                return;
            }
            if (read.sample == nullptr) {
                continue;
            }
            if (pictures == nullptr) {
                windows::PictureLayout layout;
                expect(SUCCEEDED((*opened)->picture_layout(layout)), "the layout");
                pictures = std::make_unique<windows::SharedPictures>(*device, 1, layout, split);
            }
            VideoFrame frame;
            expect(SUCCEEDED(pictures->write(*read.sample.Get(), frame)), "the upload");
            const std::optional<Pixels> pixels = reader.read(frame);
            right_pixels =
                right_pixels && pixels && number_of(*pixels) == count &&
                frame.texture.extent.height == (path == files.clip ? 180U : 1080U) &&
                (count >= 3 || pixels->bytes[pixels->pitch * (pixels->height - 1) + 100] > 200);
            pictures->take_back({frame.pool, frame.slot, frame.ready_value});
            ++count;
        }
        expect(count == 12 && right_pixels, "uploaded pictures have the right pixels");
    }
}

void plays_sound_only(MediaProvider& provider, const std::string& music) {
    Session session(provider, music, PreloadMode::Auto, /*with_video=*/false);
    if (!expect(session.opened(), "an MP3 opens")) {
        tessera::testing::err() << session.error->message << "\n";
        return;
    }
    expect(session.outcome.info.audio && session.outcome.info.width == 0 &&
               close_to(session.outcome.info.duration, 2.0, 0.15),
           "with sound and no picture");
    session.open_audio();
    expect(wait_until([&] { return sound_starts(*session.audio.recording, 0.5) > 0.0; }),
           "the sound arrives");
    expect(close_to(sound_starts(*session.audio.recording, 0.5), 1.0, 0.08), "at its time");
}

void reports_errors(MediaProvider& provider, const Files& files) {
    const auto code = [&](const std::string& src) {
        Session session(provider, src, PreloadMode::Metadata);
        return !session.opened() && session.error ? session.error->code
                                                  : static_cast<MediaErrorCode>(99);
    };
    expect(code((files.folder / "no such file.mp4").string()) == MediaErrorCode::SourceNotFound,
           "a missing file is source_not_found");
    expect(code(files.garbage) == MediaErrorCode::UnsupportedFormat,
           "a file of noise is unsupported_format");
    expect(code("https://example.invalid/clip.mp4") == MediaErrorCode::Network,
           "a URL without a network client is network");
}

void closes_at_any_time(MediaProvider& provider, const std::string& clip) {
    for (int i = 0; i < 20; ++i) {
        const Session session(provider, clip,
                              i % 2 == 0 ? PreloadMode::Auto : PreloadMode::Metadata);
        std::this_thread::sleep_for(std::chrono::milliseconds(i));
        const double before = now_seconds();
        provider.close(session.handle);
        expect(now_seconds() - before < 0.05, "a close never waits for the decoder");
    }
}

void keeps_the_color_tags() {
    using namespace tessera::rendering::rhi;
    namespace windows = tessera::platform::windows;
    using windows::MfColorTags;
    const YuvColorInfo untagged = windows::color_info(MfColorTags{}, 1080);
    expect(untagged.matrix == YuvMatrix::Bt709 && untagged.range == YuvRange::Limited &&
               untagged.primaries == YuvPrimaries::Unspecified &&
               untagged.transfer == YuvTransfer::Sdr && untagged.siting == ChromaSiting::Left &&
               windows::color_info(MfColorTags{}, 480).matrix == YuvMatrix::Bt601,
           "an untagged stream has the usual colours of its size");
    const YuvColorInfo hdr = windows::color_info(
        MfColorTags{MFVideoTransferMatrix_BT2020_10, MFNominalRange_16_235, MFVideoPrimaries_BT2020,
                    MFVideoTransFunc_2084, MFVideoChromaSubsampling_Cosited},
        2160);
    expect(hdr.matrix == YuvMatrix::Bt2020 && hdr.primaries == YuvPrimaries::Bt2020 &&
               hdr.transfer == YuvTransfer::Pq && hdr.siting == ChromaSiting::TopLeft,
           "an HDR stream says so");
    const YuvColorInfo jpeg = windows::color_info(
        MfColorTags{MFVideoTransferMatrix_BT601, MFNominalRange_0_255, MFVideoPrimaries_BT709,
                    MFVideoTransFunc_sRGB, MFVideoChromaSubsampling_MPEG1},
        720);
    expect(jpeg.matrix == YuvMatrix::Bt601 && jpeg.range == YuvRange::Full &&
               jpeg.primaries == YuvPrimaries::Bt709 && jpeg.siting == ChromaSiting::Center,
           "a camera's full-range stream keeps its centred chroma");
    expect(windows::color_info(MfColorTags{.siting = MFVideoChromaSubsampling_MPEG2}, 720).siting ==
               ChromaSiting::Left,
           "MPEG-2 chroma sits on the left column");
    const YuvColorInfo hlg = windows::color_info(
        MfColorTags{.primaries = MFVideoPrimaries_BT2020, .transfer = MFVideoTransFunc_HLG}, 2160);
    expect(hlg.transfer == YuvTransfer::Hlg && hlg.siting == ChromaSiting::TopLeft &&
               hlg.matrix == YuvMatrix::Bt2020,
           "BT.2020 without a siting is cosited both ways, and without a matrix has its own");
    const auto peak = [](MfColorTags tags) { return windows::color_info(tags, 2160).peak_nits; };
    expect(peak({.transfer = MFVideoTransFunc_2084}) == 0.0f &&
               peak({.transfer = MFVideoTransFunc_2084, .mastering_peak = 4000}) == 4000.0f &&
               peak({.transfer = MFVideoTransFunc_2084,
                     .content_peak = 1200,
                     .mastering_peak = 4000}) == 1200.0f &&
               peak({.transfer = MFVideoTransFunc_HLG, .content_peak = 1200}) == 0.0f,
           "a PQ stream's peak is its content's, then its mastering display's");
}

int run() {
    Files files;
    files.folder = std::filesystem::temp_directory_path() / "tessera_mf_decode";
    std::filesystem::create_directories(files.folder);
    files.clip = (files.folder / "clip.mp4").string();
    files.large = (files.folder / "large.mp4").string();
    files.music = (files.folder / "music.mp3").string();
    files.garbage = (files.folder / "garbage.mp4").string();
    ClipSpec large;
    large.width = 1920;
    large.height = 1080;
    large.seconds = 0.5;
    ClipSpec music;
    music.video = false;
    music.seconds = 2.0;
    const ClipResult written = write_test_clip(files.clip, {});
    if (written == ClipResult::Unavailable) {
        tessera::testing::out() << "media_foundation: skipped (no Media Foundation codecs)\n";
        return 0;
    }
    expect(written == ClipResult::Written &&
               write_test_clip(files.large, large) == ClipResult::Written,
           "the clips are written");
    const bool has_mp3 = write_test_clip(files.music, music) == ClipResult::Written;
    std::ofstream(files.garbage, std::ios::binary) << std::string(100'000, 'x');

    keeps_the_color_tags();
    const std::vector<std::uint64_t> adapters = adapter_luids();
    for (const std::uint64_t luid : adapters) {
        std::unique_ptr<PictureReader> reader = PictureReader::create(luid);
        if (reader == nullptr) {
            continue; // an adapter without Direct3D 11.1
        }
        // Both forms a renderer may ask for: one texture, or one per plane.
        for (const bool split : {false, true}) {
            tessera::testing::out()
                << "media_foundation: adapter " << luid << (split ? ", split" : "") << "\n";
            const auto provider = create_platform_media_provider(
                {.texture_caps = [luid, split] { return caps_on(luid, split); },
                 .open_url = nullptr});
            expect(provider->availability().available, "the provider is available");
            plays_every_picture(*provider, *reader, files.clip);
            seeks(*provider, *reader, files.clip);
            crops_the_padding(*provider, *reader, files.large);
            uploads_from_memory(*reader, luid, files, split);
        }
    }
    const auto provider = create_platform_media_provider();
    survives_a_renderer_that_forgets(*provider, files.clip);
    follows_the_adapter(adapters, files.clip);
    if (has_mp3) {
        plays_sound_only(*provider, files.music);
    }
    reports_errors(*provider, files);
    closes_at_any_time(*provider, files.clip);
    if (failures == 0) {
        tessera::testing::out() << "media_foundation: ok\n";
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
