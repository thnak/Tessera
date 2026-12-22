// SPDX-License-Identifier: MIT
//
// A clip through the whole player in real time (issue #1303, Windows): Media Foundation, the
// audio-master clock and the default audio device at 2% volume. Checks the pace, the distance
// between picture and sound, the end, a seek, a loop and that a paused player does nothing.
//
// Skips without the codecs. Without an audio device the picture plays on the pacer clock and the
// same checks hold.

#include "playback_support.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/hal/platform_audio_output.hpp"
#include "tessera/runtime/steady_clock.hpp"
#include "tessera/ui/media/media_player.hpp"
#include "tessera/ui/media/media_service.hpp"
#include "test_clip.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <exception>
#include <filesystem>
#include <string>

namespace {

using namespace tessera::testing::media;

constexpr double kFrame = 1.0 / 30.0;

// The player as a window drives it: a tick when it asked for one or when a provider wakes it.
class Playback {
public:
    explicit Playback(const std::string& clip)
        : output_(tessera::hal::create_audio_output()),
          service({.audio = output_.get(), .logger = &logger_}) {
        logger_.add_sink(log);
        (void)service.add_provider(std::string(platform_media_provider_id()),
                                   create_platform_media_provider());
        service.set_host_wake([this] { wake(); });
        MediaPlayerConfig config;
        config.audio_output = output_.get();
        config.wake = [this] { wake(); };
        player = std::make_unique<MediaPlayer>(MediaElementKind::Video, service, clock,
                                               service.governor(), config, &logger_);
        player->set_event_handler([this](const MediaEvent& event) { events.push_back(event); });
        player->set_volume(0.02);
        (void)player->set_sources(MediaPlayer::single_source(clip));
        (void)player->mount();
    }
    ~Playback() {
        player.reset();
        service.set_host_wake(nullptr);
    }
    Playback(const Playback&) = delete;
    Playback& operator=(const Playback&) = delete;

    // Runs the loop until `done` or for `seconds`; false on the timeout.
    bool run(double seconds, const std::function<bool()>& done = [] { return false; }) {
        const double end = clock.now_seconds() + seconds;
        while (clock.now_seconds() < end) {
            player->tick();
            ++ticks;
            if (player->state().playing && picture() >= 0.0) {
                worst_lag = std::max(worst_lag, player->state().position - picture() - kFrame);
            }
            if (done()) {
                return true;
            }
            const double until = std::min(end, player->next_wake()) - clock.now_seconds();
            std::unique_lock lock(mutex_);
            (void)signal_.wait_for(lock, std::chrono::duration<double>(std::max(0.0, until)),
                                   [this] { return woken_; });
            woken_ = false;
        }
        return false;
    }
    [[nodiscard]] std::size_t count(MediaEventKind kind) const {
        return static_cast<std::size_t>(
            std::count_if(events.begin(), events.end(),
                          [kind](const MediaEvent& event) { return event.kind == kind; }));
    }
    [[nodiscard]] double picture() const {
        const VideoFrame* const frame = player->current_frame();
        return frame != nullptr ? frame->pts : -1.0;
    }
    [[nodiscard]] double position() const {
        return player->state().position;
    }

private:
    void wake() {
        ++wakes;
        {
            const std::lock_guard lock(mutex_);
            woken_ = true;
        }
        signal_.notify_one();
    }

    tessera::diagnostics::Logger logger_;
    std::unique_ptr<tessera::hal::AudioOutput> output_;
    std::mutex mutex_;
    std::condition_variable signal_;
    bool woken_ = false;

public:
    tessera::runtime::SteadyClock clock;
    tessera::diagnostics::MemoryLogSink log;
    MediaService service;
    std::vector<MediaEvent> events;
    std::unique_ptr<MediaPlayer> player;
    std::size_t ticks = 0;
    std::atomic<std::size_t> wakes{0};
    double worst_lag = 0.0; // how long a picture stayed past its own duration
};

void plays_to_the_end(const std::string& clip) {
    Playback play(clip);
    expect(play.player->play().has_value(), "play during the open is remembered");
    if (!expect(play.run(10.0, [&] { return play.player->state().playing; }), "it starts")) {
        return;
    }
    expect(play.run(2.0, [&] { return play.position() > 0.05; }), "the clock starts");
    const double wall = play.clock.now_seconds();
    const double from = play.position();
    play.worst_lag = 0.0;
    expect(play.run(1.5) || play.player->state().playing, "it goes on");
    play.player->tick(); // the position is as old as the last tick
    const double drift = (play.position() - from) - (play.clock.now_seconds() - wall);
    expect(std::fabs(drift) < 0.03, "in real time");
    expect(play.run(5.0, [&] { return play.player->state().ended; }), "to the end");
    const VideoSchedulerStats& stats = play.player->video_stats();
    tessera::testing::out() << "media_playback: presented " << stats.presented << ", dropped "
                            << stats.dropped_late << ", ticks " << play.ticks << ", drift "
                            << drift * 1000.0 << " ms, worst picture lag "
                            << play.worst_lag * 1000.0 << " ms, "
                            << (play.log.records().empty() ? "with" : "without") << " sound\n";
    expect(stats.presented + stats.dropped_late == 90, "every picture is shown or dropped");
    expect(stats.dropped_late <= 5, "and almost none is dropped");
    expect(play.worst_lag < 0.05, "the picture follows the sound");
    expect(play.count(MediaEventKind::Ended) == 1 && play.count(MediaEventKind::Error) == 0,
           "one end, no error");

    // Ended: nothing wakes, and nothing decodes.
    (void)play.run(0.1);
    play.wakes = 0;
    play.ticks = 0;
    (void)play.run(0.5);
    expect(!std::isfinite(play.player->next_wake()) && play.wakes == 0 && play.ticks == 1,
           "an ended player is silent");

    expect(play.player->play().has_value() &&
               play.run(3.0, [&] { return play.player->state().playing && play.position() > 0.2; }),
           "it plays again");
    expect(play.picture() < 0.5, "from the start");
}

void pauses_seeks_and_loops(const std::string& clip) {
    Playback play(clip);
    (void)play.player->play();
    expect(play.run(10.0, [&] { return play.position() > 0.5; }), "it plays");
    expect(play.player->pause().has_value(), "pause");
    const double held = play.position();
    (void)play.run(0.2);
    play.wakes = 0;
    play.ticks = 0;
    (void)play.run(0.5);
    expect(play.position() == held && play.wakes == 0 && play.ticks == 1,
           "a paused player stands still and wakes nobody");

    const double asked = play.clock.now_seconds();
    expect(play.player->seek(2.0).has_value() &&
               play.run(3.0, [&] { return std::fabs(play.picture() - 2.0) < 0.002; }),
           "a paused seek shows its picture");
    tessera::testing::out() << "media_playback: a paused seek took "
                            << (play.clock.now_seconds() - asked) * 1000.0 << " ms\n";
    expect(play.position() == 2.0, "and stays there");

    play.player->set_loop(true);
    expect(play.player->play().has_value(), "play on");
    int turns = 0;
    double last = play.position();
    const bool looped = play.run(8.0, [&] {
        turns += play.position() < last ? 1 : 0;
        last = play.position();
        return turns == 2 && last > 0.3;
    });
    expect(looped && play.player->state().playing && play.count(MediaEventKind::Ended) == 0,
           "a loop starts over without an end");
    expect(play.count(MediaEventKind::Error) == 0, "no error");
}

int run() {
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "tessera_media_playback";
    std::filesystem::create_directories(folder);
    const std::string clip = (folder / "clip.mp4").string();
    if (write_test_clip(clip, {}) != ClipResult::Written) {
        tessera::testing::out() << "media_playback: skipped (no Media Foundation codecs)\n";
        return 0;
    }
    plays_to_the_end(clip);
    pauses_seeks_and_loops(clip);
    if (failures == 0) {
        tessera::testing::out() << "media_playback: ok\n";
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
