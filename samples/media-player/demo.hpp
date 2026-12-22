// SPDX-License-Identifier: MIT
//
// The media-player window: the scene, the group, the window and the media engine in the order their
// lifetimes need.
#pragma once

#include "Player.hpp"
#include "network_media.hpp"
#include "tessera/app/behavior_host.hpp"
#include "tessera/app/platform_media.hpp"
#include "tessera/app/window.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/media/media_player.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace media_sample {

struct Options {
    std::string src;
    double volume = 0.5;
    double seconds = 0.0; // close the window after this long; 0 waits for the user
    bool play = false;    // press Play once the window is up
    bool scripted = false;
    std::string capture; // scripted: a PNG of one playing frame
};

class Demo {
public:
    explicit Demo(const Options& options);
    ~Demo();
    Demo(const Demo&) = delete;
    Demo& operator=(const Demo&) = delete;

    // Empty on success; otherwise why there is no window.
    [[nodiscard]] const std::string& unavailable() const noexcept {
        return unavailable_;
    }
    [[nodiscard]] tessera::app::WindowDevice& group() noexcept {
        return group_;
    }
    [[nodiscard]] tessera::app::WindowHost& window() noexcept {
        return *window_;
    }
    [[nodiscard]] tessera::ui::Node& root() noexcept {
        return root_;
    }
    // The player behind the `Video`, for the counters; null before the first frame.
    [[nodiscard]] const tessera::ui::media::MediaPlayer* player() const;
    // Presses and releases the mouse on a part of the controls, `along` its width. False when the
    // scene has no such part.
    bool click(std::string_view part, float along = 0.5F);
    // One line: position, pictures, how far picture and sound are apart, presented frames.
    void print_counters() const;

private:
    [[nodiscard]] static tessera::app::WindowDeviceOptions device_options();

    tessera::runtime::CompletionQueue completions_;
    tessera::ui::UpdateScheduler scheduler_;
    tessera::ui::Node root_{900};
    Player view_;
    tessera::ui::assets::AssetBundle icons_;
    tessera::app::WindowDevice group_;
    std::optional<NetworkMedia> network_;
    std::optional<tessera::app::WindowHost> window_;
    std::optional<tessera::app::PlatformMedia> media_;
    std::optional<tessera::app::BehaviorBinding<Player>> behaviors_;
    std::string unavailable_;
};

// Clicks through a playback and checks the counters; the process's exit code.
[[nodiscard]] int run_scripted(Demo& demo, const Options& options);

} // namespace media_sample
