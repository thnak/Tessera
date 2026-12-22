// SPDX-License-Identifier: MIT
//
// `media_player_demo --auto CLIP`: a hidden window, real clicks on the controls and real time. It
// checks what a counter can say about playback: the pace, the distance between picture and sound,
// and that a paused or ended player presents nothing.

#include "demo.hpp"
#include "stb_image_write.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string_view>
#include <utility>
#include <vector>

namespace media_sample {
namespace {

using tessera::ui::media::MediaPlayer;

double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

class Script {
public:
    explicit Script(Demo& demo)
        : demo_(demo) {}

    // Runs the window until `done` or for `seconds`; false on the timeout.
    bool run(double seconds, const std::function<bool()>& done = [] { return false; }) {
        const double end = now() + seconds;
        while (now() < end) {
            if (demo_.window().run_once(std::min(0.05, end - now()))) {
                measure();
            }
            if (done()) {
                return true;
            }
        }
        return false;
    }
    void click(std::string_view part, float along = 0.5F) {
        check(demo_.click(part, along), part);
    }
    bool check(bool condition, std::string_view what) {
        if (!condition) {
            std::fprintf(stderr, "media-player: FAIL %.*s\n", static_cast<int>(what.size()),
                         what.data());
            failed_ = true;
        }
        return condition;
    }
    [[nodiscard]] std::uint32_t presents() const {
        return demo_.window().stats().presented;
    }
    [[nodiscard]] bool failed() const noexcept {
        return failed_;
    }
    // Position minus the time of the picture on the screen, over the presented frames.
    std::vector<double> offsets;

private:
    void measure() {
        const MediaPlayer* const player = demo_.player();
        if (player != nullptr && player->state().playing && player->current_frame() != nullptr) {
            offsets.push_back(player->state().position - player->current_frame()->pts);
        }
    }

    Demo& demo_;
    bool failed_ = false;
};

bool write_capture(Demo& demo, const std::string& path) {
    auto frame = demo.window().capture_frame_target();
    if (!frame) {
        return false;
    }
    for (std::size_t i = 0; frame->bgra && i + 3 < frame->rgba.size(); i += 4) {
        std::swap(frame->rgba[i], frame->rgba[i + 2]);
    }
    return stbi_write_png(path.c_str(), static_cast<int>(frame->width),
                          static_cast<int>(frame->height), 4, frame->rgba.data(),
                          static_cast<int>(frame->width) * 4) != 0;
}

// Nothing may present while the player stands still. The controls get a second to settle.
void check_idle(Script& script, std::string_view what) {
    (void)script.run(1.0);
    const std::uint32_t before = script.presents();
    (void)script.run(1.0);
    std::printf("media-player: %.*s, %u presents in a second\n", static_cast<int>(what.size()),
                what.data(), script.presents() - before);
    script.check(script.presents() == before, "it presents nothing while it stands still");
}

} // namespace

int run_scripted(Demo& demo, const Options& options) {
    Script script(demo);
    const auto state = [&demo] { return demo.player()->state(); };
    (void)script.run(10.0, [&] {
        const MediaPlayer* const player = demo.player();
        return player != nullptr && (player->last_error() || player->current_frame() != nullptr);
    });
    const MediaPlayer* const player = demo.player();
    if (!script.check(player != nullptr, "the scene has a player")) {
        return 1;
    }
    if (player->last_error() &&
        player->last_error()->code == tessera::ui::media::MediaErrorCode::UnsupportedFormat) {
        std::printf("media-player: skipped (no codec for this file)\n");
        return 0;
    }
    if (!script.check(player->current_frame() != nullptr, "the first picture shows")) {
        return 1;
    }
    const double duration = state().duration;

    script.click("play-button");
    script.check(script.run(3.0, [&] { return state().playing && state().position > 0.05; }),
                 "a click on Play starts it");
    script.offsets.clear();
    const double wall = now();
    const double from = state().position;
    const std::uint32_t presents = script.presents();
    (void)script.run(std::min(1.5, duration * 0.4));
    const double played = state().position - from;
    const double passed = now() - wall;
    const auto [least, most] = std::minmax_element(script.offsets.begin(), script.offsets.end());
    if (!script.check(!script.offsets.empty(), "frames present while it plays")) {
        return 1;
    }
    std::printf("media-player: %.0f ms played in %.0f ms, %u presents, sound minus picture "
                "%.1f to %.1f ms\n",
                played * 1000.0, passed * 1000.0, script.presents() - presents, *least * 1000.0,
                *most * 1000.0);
    script.check(std::fabs(played - passed) < 0.06, "in real time");
    script.check(*least > -0.02 && *most < 0.08, "picture and sound stay together");
    if (!options.capture.empty()) {
        script.check(write_capture(demo, options.capture), "a capture");
    }

    script.click("play-button");
    script.check(script.run(1.0, [&] { return !state().playing; }), "a second click pauses");
    check_idle(script, "paused");

    script.click("seek-bar", 0.9F);
    script.check(
        script.run(3.0, [&] { return std::fabs(state().position - duration * 0.9) < 0.1; }),
        "a click on the seek bar seeks");
    script.click("play-button");
    script.check(script.run(duration * 0.1 + 3.0, [&] { return state().ended; }), "to the end");
    check_idle(script, "ended");

    demo.print_counters();
    script.check(player->video_stats().dropped_late * 10 <= player->video_stats().presented,
                 "few pictures are dropped");
    script.check(!player->last_error().has_value(), "no error");
    if (!script.failed()) {
        std::printf("media-player: ok\n");
    }
    return script.failed() ? 1 : 0;
}

} // namespace media_sample
