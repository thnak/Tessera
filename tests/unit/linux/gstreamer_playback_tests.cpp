// SPDX-License-Identifier: MIT
//
// The GStreamer provider over real plugins (issue #1303): pictures and sound from a file and from a
// byte source, seeks, the metadata open, errors, and a clip through `MediaPlayer` to its end under
// a manual clock and a manual audio device. Nothing is judged by the wall clock; it only bounds the
// wait for GStreamer's threads. Skips where GStreamer or a plugin is missing.

#include "gst_api.hpp"
#include "gstreamer_test_clip.hpp"
#include "tessera/hal/manual_audio_output.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/media/media_player.hpp"
#include "tessera/ui/media/media_service.hpp"
#include "tessera/ui/media/platform_media.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

using namespace tessera::ui::media;
namespace hal = tessera::hal;

constexpr double kFrame = 1.0 / 30.0;

int failures = 0;

bool expect(bool condition, std::string_view what) {
    if (!condition) {
        tessera::testing::err() << "FAIL: gstreamer_playback: " << what << "\n";
        ++failures;
    }
    return condition;
}

[[nodiscard]] bool near(double a, double b) {
    return std::fabs(a - b) < 2e-3;
}

// What the provider's threads signal; the test sleeps on it.
class Wake {
public:
    void signal() {
        {
            const std::lock_guard lock(mutex_);
            signalled_ = true;
        }
        ready_.notify_all();
    }
    // Until `done`, which is asked after every signal; false after ten seconds.
    template<typename Done> bool until(Done done) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!done()) {
            if (std::chrono::steady_clock::now() > deadline) {
                return false;
            }
            std::unique_lock lock(mutex_);
            (void)ready_.wait_for(lock, std::chrono::milliseconds(5),
                                  [this] { return signalled_; });
            signalled_ = false;
        }
        return true;
    }

private:
    std::mutex mutex_;
    std::condition_variable ready_;
    bool signalled_ = false;
};

class MemoryBytes final : public MediaByteSource {
public:
    MemoryBytes(std::string bytes, bool fail_reads)
        : bytes_(std::move(bytes)),
          fail_(fail_reads) {}
    void open(std::function<void(InfoResult)> on_done) override {
        on_done(Info{bytes_.size(), "video/quicktime"});
    }
    void read(std::uint64_t offset, std::size_t size,
              std::function<void(ReadResult)> on_done) override {
        if (fail_) {
            on_done(std::unexpected(MediaError{MediaErrorCode::Network, "the server went away"}));
            return;
        }
        const std::size_t from = std::min<std::uint64_t>(offset, bytes_.size());
        on_done(bytes_.substr(from, size));
    }
    void cancel() override {}

private:
    std::string bytes_;
    bool fail_;
};

// One source driven without a player.
class Session {
public:
    Session(MediaProvider& provider, Wake& wake, const std::string& src, PreloadMode mode,
            bool pictures = true)
        : provider_(provider),
          wake_(wake) {
        outputs.audio = std::make_shared<AudioTrack>();
        if (pictures) {
            outputs.video = std::make_shared<VideoFrameQueue>();
            outputs.video->set_consumer_notify([&wake] { wake.signal(); });
        }
        const auto opened = provider.open(MediaSource{src, {}}, mode, 0.0);
        if (!opened) {
            result = std::unexpected(opened.error());
            return;
        }
        handle = opened->handle;
        provider.attach_outputs(handle, outputs);
        expect(wake_.until([&] {
            auto polled = provider_.poll_open(handle);
            if (polled) {
                result = std::move(*polled);
            }
            return polled.has_value();
        }),
               "the open answers");
    }
    ~Session() {
        if (outputs.video) {
            outputs.video->close();
        }
        outputs.audio->close();
        provider_.close(handle);
    }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Every picture until the end of the stream; the sound is taken and dropped.
    std::vector<VideoFrame> pictures() {
        outputs.audio->discard_all({48000, 2});
        std::vector<VideoFrame> out;
        expect(wake_.until([&] {
            while (auto frame = outputs.video->pop()) {
                out.push_back(*frame);
            }
            return outputs.video->ended() || provider_.sample(handle, 0.0).error;
        }),
               "the stream ends");
        return out;
    }
    void seek(double position, MediaEpoch epoch) {
        outputs.video->begin_epoch(epoch);
        outputs.audio->begin_epoch(epoch);
        expect(provider_.seek(handle, position, epoch).has_value(), "seek");
    }

    MediaOutputs outputs;
    MediaHandle handle = 0;
    std::expected<MediaOpenOutcome, MediaError> result;

private:
    MediaProvider& provider_;
    Wake& wake_;
};

// `AudioPlayer`: no picture output, so no picture is decoded, and the sound plays to its end.
void plays_the_sound_alone(MediaProvider& provider, Wake& wake, const std::string& clip) {
    hal::ManualAudioOutput device;
    Session session(provider, wake, clip, PreloadMode::Auto, /*pictures=*/false);
    if (!expect(session.result.has_value(), "the clip opens without a picture output")) {
        return;
    }
    expect(session.result->info.width == 0 &&
               session.outputs.audio->open(device, {48000, 2}).has_value(),
           "sound only");
    session.outputs.audio->set_playing(true);
    expect(wake.until([&] {
        device.advance(0.01);
        return device.streams().front()->written_frames >= 48000;
    }),
           "all of the sound");
}

// A system without the libraries: nothing loads, and nothing crashes.
void refuses_a_missing_library() {
    tessera::platform::gstreamer::GstApi api;
    expect(!tessera::platform::gstreamer::load_gst_api(
               api, {.gstreamer = "libtessera-no-such-gstreamer.so"}),
           "a missing library");
}

void check_pictures(const std::vector<VideoFrame>& frames, const std::string& what) {
    if (!expect(frames.size() == 30, what + ": every picture")) {
        return;
    }
    bool timed = true;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        timed = timed && near(frames[i].pts, static_cast<double>(i) * kFrame) &&
                near(frames[i].duration, kFrame);
    }
    expect(timed, what + ": in order, at their times");
    const VideoPixels* const pixels = frames.back().pixels.get();
    expect(pixels != nullptr && pixels->width == 64 && pixels->height == 48 &&
               pixels->row_pitch == 256 && pixels->data[0] > 200 && pixels->data[1] < 60 &&
               pixels->data[2] < 60 && pixels->data[3] == 255,
           what + ": red RGBA pixels in memory");
}

void decodes_and_seeks(MediaProvider& provider, Wake& wake, const std::string& clip) {
    Session session(provider, wake, clip, PreloadMode::Auto);
    if (!expect(session.result.has_value(), "the clip opens")) {
        return;
    }
    const MediaInfo& info = session.result->info;
    expect(info.width == 64 && info.height == 48 && near(info.duration, 1.0) && !info.is_live &&
               info.audio == hal::AudioFormat{48000, 2} && session.result->decoder_created &&
               session.result->first_frame_decoded,
           "what it is");
    check_pictures(session.pictures(), "a file");

    session.seek(0.5, 1);
    std::vector<VideoFrame> after = session.pictures();
    expect(after.size() == 15 && near(after.front().pts, 0.5) && after.front().epoch == 1,
           "a seek starts at its picture");
    session.seek(1.0, 2);
    after = session.pictures();
    expect(after.size() == 1 && near(after.front().pts, 29 * kFrame),
           "a seek to the end shows the last picture");

    // Reclaimed and decoding again.
    provider.trim_prefetch(session.handle);
    expect(provider.start_decoding(session.handle).has_value(), "decode again");
    session.seek(0.2, 3);
    after = session.pictures();
    expect(after.size() == 24 && near(after.front().pts, 0.2), "after a trim");
    expect(!provider.sample(session.handle, 0.0).error.has_value(), "no error");
}

void writes_the_sound(MediaProvider& provider, Wake& wake, const std::string& clip) {
    hal::ManualAudioOutput device;
    Session session(provider, wake, clip, PreloadMode::Auto);
    if (!session.result) {
        return;
    }
    expect(session.outputs.audio->open(device, {48000, 2}).has_value(), "a device");
    session.outputs.audio->set_playing(true);
    expect(wake.until([&] {
        device.advance(0.01);
        while (session.outputs.video->pop()) {
        }
        return device.streams().front()->written_frames >= 48000;
    }),
           "one second of sound, all of it");
    expect(device.streams().front()->written_frames == 48000, "and no more");
}

void reads_only_the_header(MediaProvider& provider, Wake& wake, const std::string& clip) {
    Session session(provider, wake, clip, PreloadMode::Metadata);
    if (!expect(session.result.has_value(), "a metadata open")) {
        return;
    }
    const MediaOpenOutcome& outcome = *session.result;
    expect(outcome.info.width == 64 && outcome.info.height == 48 &&
               near(outcome.info.duration, 1.0) && outcome.info.audio.has_value() &&
               outcome.metadata_fetched && !outcome.decoder_created &&
               !outcome.first_frame_decoded && session.outputs.video->size() == 0,
           "the header, no decoder");
    expect(provider.start_decoding(session.handle).has_value(), "then it plays");
    check_pictures(session.pictures(), "after a metadata open");
}

void turns_a_phone_clip(MediaProvider& provider, Wake& wake, const std::string& clip) {
    for (const PreloadMode mode : {PreloadMode::Metadata, PreloadMode::Auto}) {
        Session session(provider, wake, clip, mode);
        expect(session.result && session.result->info.width == 48 &&
                   session.result->info.height == 64,
               "a turned clip reports its upright size");
        if (mode == PreloadMode::Auto) {
            const std::vector<VideoFrame> frames = session.pictures();
            expect(!frames.empty() && frames.front().pixels->width == 48 &&
                       frames.front().pixels->height == 64,
                   "and its pictures are upright");
        }
    }
}

void reads_a_byte_source(Wake& wake, const std::string& clip) {
    std::ifstream file(clip, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(file), {}};
    for (const bool fail : {false, true}) {
        PlatformMediaConfig config;
        config.open_url = [&](const std::string&) {
            return std::make_shared<MemoryBytes>(bytes, fail);
        };
        const auto provider = create_platform_media_provider(std::move(config));
        provider->set_wake([&wake] { wake.signal(); });
        Session session(*provider, wake, "https://example.test/clip.mov", PreloadMode::Auto);
        if (fail) {
            expect(!session.result && session.result.error().code == MediaErrorCode::Network,
                   "a failed read is a network error");
        } else if (expect(session.result.has_value(), "a byte source opens")) {
            check_pictures(session.pictures(), "a byte source");
        }
    }
}

void reports_errors(MediaProvider& provider, Wake& wake, const std::filesystem::path& folder) {
    {
        Session session(provider, wake, (folder / "missing.mp4").string(), PreloadMode::Auto);
        expect(!session.result && session.result.error().code == MediaErrorCode::SourceNotFound,
               "a missing file");
    }
    const std::string text = (folder / "text.mp4").string();
    std::ofstream(text) << "this is not a video, only some text long enough to be typefound\n";
    Session session(provider, wake, text, PreloadMode::Auto);
    expect(!session.result && session.result.error().code == MediaErrorCode::UnsupportedFormat,
           "a file that is no media");
    Session network(provider, wake, "https://example.test/a.mp4", PreloadMode::Auto);
    expect(!network.result && network.result.error().code == MediaErrorCode::Network,
           "no network client");
}

void plays_to_the_end(const std::string& clip) {
    Wake wake;
    tessera::runtime::ManualClock clock{100.0};
    hal::ManualAudioOutput audio;
    MediaService service({.audio = &audio});
    (void)service.add_provider(std::string(platform_media_provider_id()),
                               create_platform_media_provider());
    service.set_host_wake([&wake] { wake.signal(); });
    MediaPlayerConfig config;
    config.audio_output = &audio;
    config.wake = [&wake] { wake.signal(); };
    MediaPlayer player(MediaElementKind::Video, service, clock, service.governor(), config);
    std::size_t ended = 0;
    std::size_t errors = 0;
    player.set_event_handler([&](const MediaEvent& event) {
        ended += event.kind == MediaEventKind::Ended ? 1U : 0U;
        errors += event.kind == MediaEventKind::Error ? 1U : 0U;
    });
    (void)player.set_sources(MediaPlayer::single_source(clip));
    (void)player.mount();
    (void)player.play();
    double furthest = 0.0;
    expect(wake.until([&] {
        player.tick();
        if (player.current_frame() != nullptr) {
            furthest = std::max(furthest, player.current_frame()->pts);
        }
        audio.advance(0.005);
        clock.advance(0.005);
        return ended > 0 || errors > 0;
    }),
           "the player finishes");
    expect(ended == 1 && errors == 0 && near(furthest, 29 * kFrame),
           "at the last picture, without an error");
    service.set_host_wake(nullptr);
}

} // namespace

int main() {
    refuses_a_missing_library();
    if (platform_media_provider_id() != "gstreamer") {
        tessera::testing::err() << "gstreamer_playback: skipped (no GStreamer provider)\n";
        return 0;
    }
    // One folder per process: two runs at once must not delete each other's clips.
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() /
        ("tessera_gstreamer_playback_" + std::to_string(::getpid()));
    std::filesystem::create_directories(folder);
    const std::string clip = (folder / "clip.mov").string();
    const std::string turned = (folder / "turned.mov").string();
    if (!tessera::testing::media::write_gstreamer_clip(clip) ||
        !tessera::testing::media::write_gstreamer_clip(turned, "image-orientation=rotate-90")) {
        tessera::testing::err() << "gstreamer_playback: skipped (GStreamer or a plugin missing)\n";
        return 0;
    }
    Wake wake;
    {
        const auto provider = create_platform_media_provider();
        provider->set_wake([&wake] { wake.signal(); });
        expect(provider->availability().available, "available");
        decodes_and_seeks(*provider, wake, clip);
        writes_the_sound(*provider, wake, clip);
        plays_the_sound_alone(*provider, wake, clip);
        reads_only_the_header(*provider, wake, clip);
        turns_a_phone_clip(*provider, wake, turned);
        reports_errors(*provider, wake, folder);
        expect(provider->decode_answers_final() &&
                   provider->can_decode({"a.mov", "video/quicktime"}) != DecodeSupport::No,
               "can_decode after the plugin scan");
    }
    reads_a_byte_source(wake, clip);
    plays_to_the_end(clip);
    std::filesystem::remove_all(folder);
    return failures == 0 ? 0 : 1;
}
