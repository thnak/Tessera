// SPDX-License-Identifier: MIT
//
// media-player: `Player.tsx` in a window, with the platform's codecs and audio device.
//
//   media_player_demo SOURCE [--play] [--volume V] [--seconds N]    a file or an https URL
//   media_player_demo --auto SOURCE [--volume V] [--capture OUT.png]
//
// The window prints one line of counters per second while it plays.

#include "demo.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string_view>

namespace {

int run_window(media_sample::Demo& demo, const media_sample::Options& options) {
    tessera::runtime::RuntimeLoop& loop = demo.group().loop();
    (void)loop.timer_queue()->schedule_periodic(loop.now_seconds() + 1.0, 1.0, [&demo] {
        const tessera::ui::media::MediaPlayer* const player = demo.player();
        if (player != nullptr && player->state().playing) {
            demo.print_counters();
        }
    });
    if (options.play) {
        (void)loop.timer_queue()->schedule_one_shot(loop.now_seconds() + 0.2, [&demo] {
            (void)demo.click("play-button");
            demo.window().wake();
        });
    }
    if (options.seconds > 0.0) {
        (void)loop.timer_queue()->schedule_one_shot(loop.now_seconds() + options.seconds,
                                                    [&demo] { demo.window().window()->close(); });
    }
    (void)demo.window().run();
    demo.print_counters();
    return demo.window().stats().stalled ? 1 : 0;
}

} // namespace

int main(int argc, char** argv) {
    media_sample::Options options;
    bool valid = true;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        const bool has_value = i + 1 < argc;
        if (arg == "--auto") {
            options.scripted = true;
        } else if (arg == "--play") {
            options.play = true;
        } else if (arg == "--volume" && has_value) {
            options.volume = std::atof(argv[++i]);
        } else if (arg == "--seconds" && has_value) {
            options.seconds = std::atof(argv[++i]);
        } else if (arg == "--capture" && has_value) {
            options.capture = argv[++i];
        } else if (!arg.starts_with("--") && options.src.empty()) {
            options.src = arg;
        } else {
            valid = false;
        }
    }
    if (!valid || options.src.empty()) {
        std::fprintf(stderr, "usage: media_player_demo [--auto] SOURCE [--play] [--volume 0..1] "
                             "[--seconds N] [--capture OUT.png]\n");
        return 2;
    }
    if (options.scripted && !options.src.starts_with("https://") &&
        !std::filesystem::exists(options.src)) {
        std::printf("media-player: skipped (no such file: %s)\n", options.src.c_str());
        return 0;
    }
    media_sample::Demo demo(options);
    if (!demo.unavailable().empty()) {
        std::printf("media-player: skipped (%s)\n", demo.unavailable().c_str());
        return 0;
    }
    return options.scripted ? media_sample::run_scripted(demo, options) : run_window(demo, options);
}
