// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/media/media_host.hpp"
#include "tessera/ui/media/media_types.hpp"
#include "tessera/ui/scene/aria_key.hpp"
#include "tessera/ui/scene/node_types.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace tessera::ui {
struct Event;
class Node;
} // namespace tessera::ui

namespace tessera::ui::media {

// What a press, a drag or a key on the chrome asks for.
class MediaChromeActions {
public:
    virtual void toggle_playing() = 0;
    virtual void seek_to(double position) = 0;
    virtual void change_volume(double volume) = 0;
    virtual void toggle_muted() = 0;
    virtual void toggle_fullscreen() = 0;
    virtual void retry() = 0;
    virtual void go_live() = 0;
    // The built nodes were destroyed with the scene around them.
    virtual void nodes_destroyed() = 0;

protected:
    ~MediaChromeActions() = default;
};

// What the chrome shows.
struct MediaChromeState {
    bool controls = true;
    bool picture = false; // the surface has something to draw
    bool failed = false;
    bool playing = false;
    bool buffering = false;
    bool muted = false;
    bool live = false;
    bool at_live_edge = false;
    bool can_fullscreen = false;
    bool fullscreen = false;
    double position = 0.0;
    double buffered = 0.0;
    double seek_start = 0.0;
    double seek_end = 0.0;
    double live_latency = 0.0;
    double volume = 1.0;
    // The size of the picture, 0 while unknown: the surface takes its aspect ratio.
    int width = 0;
    int height = 0;
};

// The parts of a `Video` or `AudioPlayer` (docs/specs/media-components-v1.md section 8) as scene
// nodes under the element's own node, with the look in `packages/tessera-ui/media.css`. The scene
// owns the nodes; this class keeps the text they borrow and must outlive or `release` them.
class MediaChrome final {
public:
    MediaChrome(MediaElementKind kind, MediaChromeActions& actions);
    ~MediaChrome();
    MediaChrome(const MediaChrome&) = delete;
    MediaChrome& operator=(const MediaChrome&) = delete;

    void build(Node& host);
    // Forgets the nodes without touching what the scene owns besides the bindings into this object.
    void release();
    void sync(const MediaChromeState& state, const MediaChromeStrings& strings);
    void set_poster(std::string_view src, std::string_view fit);

    [[nodiscard]] Node* host() const noexcept {
        return host_;
    }
    [[nodiscard]] Node* surface() const noexcept {
        return surface_;
    }

private:
    // A borrowed aria value with its owner. The new text lives at a new address, so the node sees
    // the change.
    struct Text {
        std::unique_ptr<std::string> value;
        void set(Node& node, AriaKey key, std::string_view next);
    };
    class Sentinel;
    enum class Drag : std::uint8_t { None, Seek, Volume };

    [[nodiscard]] Node& add(Node& parent, std::string_view kind, std::string_view classes,
                            std::string_view part = {});
    [[nodiscard]] Node& add_button(Node& parent, std::string_view classes, std::string_view part,
                                   std::string_view icon, void (*click)(void*, const Event&));
    void build_controls(Node& host);
    // Shows a part, or takes it and its room away.
    static void show(Node* node, bool visible);
    void set_icon(Node& button, std::string_view asset);
    void sync_seek_bar(const MediaChromeState& state, const MediaChromeStrings& strings);
    void sync_volume(const MediaChromeState& state, const MediaChromeStrings& strings);

    static void on_key(void* self, const Event& event);
    static void on_seek_pointer(void* self, const Event& event);
    static void on_volume_pointer(void* self, const Event& event);
    [[nodiscard]] bool handle_key(const Event& event);
    void seek_by(double seconds);

    MediaElementKind kind_;
    MediaChromeActions* actions_;
    MediaChromeState shown_;
    MediaChromeStrings strings_;
    double drag_position_ = 0.0;
    Drag drag_ = Drag::None;

    Sentinel* sentinel_ = nullptr;
    Node* host_ = nullptr;
    Node* surface_ = nullptr;
    Node* poster_ = nullptr;
    Node* error_ = nullptr;
    Node* error_text_ = nullptr;
    Node* retry_ = nullptr;
    Node* controls_ = nullptr;
    Node* play_ = nullptr;
    Node* seek_ = nullptr;
    Node* seek_buffered_ = nullptr;
    Node* seek_fill_ = nullptr;
    Node* seek_thumb_ = nullptr;
    Node* time_ = nullptr;
    Node* live_ = nullptr;
    Node* live_latency_ = nullptr;
    Node* mute_ = nullptr;
    Node* volume_ = nullptr;
    Node* volume_fill_ = nullptr;
    Node* fullscreen_ = nullptr;

    std::string poster_src_;
    std::string poster_fit_ = "contain";
    Text play_label_;
    Text seek_label_;
    Text seek_max_;
    Text seek_min_;
    Text seek_now_;
    Text seek_text_;
    Text mute_label_;
    Text volume_label_;
    Text volume_now_;
    Text fullscreen_label_;
    Text live_label_;
    Text retry_label_;
};

// "1:05", "1:02:03"; "0:00" for anything that is not a time.
[[nodiscard]] std::string media_time_text(double seconds);

} // namespace tessera::ui::media
