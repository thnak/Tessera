// SPDX-License-Identifier: MIT

#include "demo.hpp"
#include "media_sample_vector_assets.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string_view>

namespace media_sample {
namespace {

std::string read_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// The library sheet of the controls, then the sample's own rules.
tessera::ui::style::CompiledStyleSheet sheet() {
    return tessera::ui::style::compile_stylesheet(
        read_text(TESSERA_SAMPLE_ROOT "/packages/tessera-ui/media.css") + "\n" +
        read_text(TESSERA_SAMPLE_ROOT "/samples/media-player/player.css"));
}

tessera::ui::Node* find_part(tessera::ui::Node& node, std::string_view part) {
    if (node.part() == part) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (tessera::ui::Node* const found = find_part(*child, part)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

tessera::app::WindowDeviceOptions Demo::device_options() {
    tessera::app::WindowDeviceOptions options;
    options.font_path = TESSERA_SAMPLE_FONT;
    options.network_images = false;
    return options;
}

Demo::Demo(const Options& options)
    : view_(options.src, options.volume),
      icons_(gen::vector_assets::bundle()),
      group_(device_options()) {
    view_.build(root_);
    view_.attach_scheduler(scheduler_);
    if (!group_.available()) {
        unavailable_ = "no graphics device";
        return;
    }
    tessera::app::WindowOptions window;
    window.title = "Tessera media player";
    window.width = 960;
    window.height = 600;
    window.visible = !options.scripted;
    window.font_path = TESSERA_SAMPLE_FONT;
    window.vector_assets = &icons_;
    group_.loop().set_completion_queue(&completions_);
    group_.set_completion_wake(&completions_);
    window_.emplace(root_, sheet(), window, group_, &scheduler_);
    if (!window_->available()) {
        unavailable_ = "no window backend or presentation surface";
        return;
    }
    if (const auto theme = tessera::ui::style::parse_theme_asset(
            read_text(TESSERA_SAMPLE_ROOT "/packages/tessera-ui/themes/instrument.theme.json"))) {
        window_->host().register_embedded_theme(tessera::ui::style::serialize_theme_asset(*theme));
        (void)window_->host().set_theme("instrument-dark");
    }

    // Playback: the platform's codecs and audio device, with `https` over the app's HTTP client.
    tessera::app::PlatformMediaOptions media;
    if (options.src.starts_with("https://")) {
        network_.emplace(group_, completions_);
        media.open_url = network_->sources();
    }
    media_.emplace(*window_, std::move(media));
    behaviors_.emplace(*window_, view_, media_->host());
    view_.mount();
}

Demo::~Demo() {
    view_.unmount();
    view_.detach_scheduler(scheduler_);
}

const tessera::ui::media::MediaPlayer* Demo::player() const {
    if (!media_) {
        return nullptr;
    }
    const auto players = const_cast<tessera::app::PlatformMedia&>(*media_).host()->video_players();
    return players.empty() ? nullptr : players.front();
}

bool Demo::click(std::string_view part, float along) {
    const tessera::ui::Node* const node = find_part(root_, part);
    if (node == nullptr) {
        return false;
    }
    const auto box = node->world_bounds();
    tessera::ui::InputEvent event;
    event.x = box.x + box.width * along;
    event.y = box.y + box.height * 0.5F;
    event.pointer_kind = tessera::ui::PointerKind::Mouse;
    event.button = tessera::ui::PointerButton::Left;
    event.is_primary = true;
    event.type = tessera::ui::InputEventType::PointerDown;
    (void)window_->post_input(event);
    event.type = tessera::ui::InputEventType::PointerUp;
    (void)window_->post_input(event);
    return true;
}

void Demo::print_counters() const {
    const tessera::ui::media::MediaPlayer* const player = this->player();
    if (player == nullptr) {
        return;
    }
    const tessera::ui::media::MediaPlayerState& state = player->state();
    const tessera::ui::media::VideoFrame* const frame = player->current_frame();
    std::printf("media-player: %s %.2f/%.2f s, picture %+.0f ms from the sound, shown %llu, "
                "dropped %llu, presents %u\n",
                state.playing ? "playing" : "stopped", state.position, state.duration,
                frame != nullptr ? (frame->pts - state.position) * 1000.0 : 0.0,
                static_cast<unsigned long long>(player->video_stats().presented),
                static_cast<unsigned long long>(player->video_stats().dropped_late),
                window_->stats().presented);
    if (player->last_error()) {
        std::printf("media-player: error: %s\n", player->last_error()->message.c_str());
    }
    (void)std::fflush(stdout);
}

} // namespace media_sample
