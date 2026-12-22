// SPDX-License-Identifier: MIT
//
// `MediaHost`: what a window lends to the `Video` and `AudioPlayer` nodes of its scene
// (docs/design/media-engine/runtime.md). It carries the app's `MediaService`, the clock, the
// device the pictures are imported on, the wake of a parked window and the fullscreen operation,
// and it is the paint hook that puts each picture into its node.
//
// UI thread only, except `request_wake`. One host per `MediaService`: the service has one wake.
// Destroy it after the components that play through it are detached and before the service.

#pragma once

#include "tessera/ui/media/media_service.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

#include <atomic>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace tessera::rendering::rhi {
class Device;
} // namespace tessera::rendering::rhi

namespace tessera::runtime {
class Clock;
} // namespace tessera::runtime

namespace tessera::ui::media {

class MediaPlayer;
class MediaSurface;

// The words of the library chrome. English by default; an app sets its own language here.
struct MediaChromeStrings {
    std::string play = "Play";
    std::string seek = "Seek";
    std::string volume = "Volume";
    std::string mute = "Mute";
    std::string fullscreen = "Full screen";
    std::string live = "Live";
    std::string retry = "Retry";
    std::string error = "This media cannot be played.";
    // The slider's value text: "1:05 of 3:20".
    std::string of = "of";
};

struct MediaHostConfig {
    // The device of the window, asked again for every import because a recovery may replace it.
    // Empty or null shows posters only.
    std::function<rendering::rhi::Device*()> device = nullptr;
    // Ends the window's idle park from any thread. Must be cheap.
    std::function<void()> wake = nullptr;
    // The root of the window's scene. An element that is not under it (a conditional branch out of
    // the tree) has no player. Empty takes every element as in the scene.
    std::function<const Node*()> root = nullptr;
    // The window's fullscreen operation; empty hides the button.
    std::function<void(bool)> set_fullscreen = nullptr;
    std::function<bool()> fullscreen = nullptr;
    MediaChromeStrings strings = {};
};

class MediaHost final : public paint::NodePaintHook {
public:
    // `clock` is the clock the host's frame ticks are taken from.
    MediaHost(MediaService& service, runtime::Clock& clock, MediaHostConfig config = {});
    ~MediaHost() override;
    MediaHost(const MediaHost&) = delete;
    MediaHost& operator=(const MediaHost&) = delete;

    [[nodiscard]] MediaService& service() const noexcept {
        return *service_;
    }
    [[nodiscard]] runtime::Clock& clock() const noexcept {
        return *clock_;
    }
    [[nodiscard]] const MediaHostConfig& config() const noexcept {
        return config_;
    }
    [[nodiscard]] rendering::rhi::Device* device() const {
        return config_.device ? config_.device() : nullptr;
    }

    // Any thread: something a player waits for has happened. The next deadline query answers "now".
    void request_wake();
    [[nodiscard]] bool wake_pending() const noexcept {
        return wake_pending_.load(std::memory_order_acquire);
    }
    // The driver is about to tick every player.
    void begin_tick() noexcept {
        wake_pending_.store(false, std::memory_order_release);
    }

    void add_surface(MediaSurface& surface);
    void remove_surface(const MediaSurface& surface) noexcept;
    [[nodiscard]] std::size_t surface_count() const noexcept {
        return surfaces_.size();
    }
    // The players behind the mounted `Video` elements, for diagnostics: their `state()` and
    // `video_stats()` say how playback goes. Valid until the next tick.
    [[nodiscard]] std::vector<const MediaPlayer*> video_players() const;

    // --- paint::NodePaintHook ------------------------------------------------------------------
    void paint_node_content(const Node& node, const rendering::rhi::Rect& border_box, float opacity,
                            paint::PaintSink& sink) const override;
    void on_device_lost() override;

private:
    MediaService* service_;
    runtime::Clock* clock_;
    MediaHostConfig config_;
    std::vector<MediaSurface*> surfaces_;
    std::atomic<bool> wake_pending_{false};
};

} // namespace tessera::ui::media
