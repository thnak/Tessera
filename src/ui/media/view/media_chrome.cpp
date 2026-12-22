// SPDX-License-Identifier: MIT

#include "media_chrome.hpp"
#include "tessera/ui/paint/image_fit.hpp"
#include "tessera/ui/paint/remote_image_binding.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <memory>
#include <utility>

namespace tessera::ui::media {
namespace {

// One process-wide id range for the nodes built here, between the Markdown range (1 << 60) and the
// capsule range (1 << 61). The UI thread is the only builder.
NodeId g_next_node_id = (NodeId{1} << 60) | (NodeId{1} << 59);

// A press reaches only the node it hits, so the parts a control is drawn with stay out of its way.
// The style is what counts in a window: the cascade writes the flag again and inherits it.
void ignore_presses(Node& node) {
    node.set_pointer_events(false);
    (void)node.set_inline_style_text("pointer-events", "none");
}

} // namespace

// The first child of the element. It dies with the scene around it, which is how the binding learns
// that a removed branch took its nodes: playback must not go on without them.
class MediaChrome::Sentinel final : public Node {
public:
    Sentinel(NodeId id, MediaChrome& chrome)
        : Node(id),
          chrome_(&chrome) {}
    ~Sentinel() override {
        if (chrome_ != nullptr) {
            MediaChrome& chrome = *std::exchange(chrome_, nullptr);
            chrome.sentinel_ = nullptr;
            chrome.actions_->nodes_destroyed();
        }
    }
    void forget() noexcept {
        chrome_ = nullptr;
    }

private:
    MediaChrome* chrome_;
};

void MediaChrome::Text::set(Node& node, AriaKey key, std::string_view next) {
    if (value != nullptr && *value == next) {
        return;
    }
    auto replacement = std::make_unique<std::string>(next);
    (void)node.set_aria(key, *replacement);
    value = std::move(replacement);
}

MediaChrome::MediaChrome(MediaElementKind kind, MediaChromeActions& actions)
    : kind_(kind),
      actions_(&actions) {}

MediaChrome::~MediaChrome() {
    release();
}

void MediaChrome::release() {
    if (sentinel_ != nullptr) {
        // The nodes live on: nothing in them may still point here.
        std::exchange(sentinel_, nullptr)->forget();
        (void)host_->unbind_event(EventType::KeyDown, this);
        for (Node* node : {play_, seek_, live_, mute_, volume_, fullscreen_, retry_}) {
            if (node != nullptr) {
                node->clear_event_bindings();
                node->clear_aria();
            }
        }
        if (poster_ != nullptr) {
            poster_->clear_paint_data();
        }
        for (Node* node : {play_, live_, mute_, fullscreen_}) {
            if (node != nullptr) {
                node->set_focusable(false);
            }
        }
    }
    for (Node** node : {&host_, &surface_, &poster_, &error_, &error_text_, &retry_, &controls_,
                        &play_, &seek_, &seek_buffered_, &seek_fill_, &seek_thumb_, &time_, &live_,
                        &live_latency_, &mute_, &volume_, &volume_fill_, &fullscreen_}) {
        *node = nullptr;
    }
    drag_ = Drag::None;
}

Node& MediaChrome::add(Node& parent, std::string_view kind, std::string_view classes,
                       std::string_view part) {
    auto node = std::make_unique<Node>(g_next_node_id++);
    node->set_element_kind(kind);
    node->set_class_name(classes);
    if (!part.empty()) {
        node->set_part(part);
    }
    return parent.add_child(std::move(node));
}

Node& MediaChrome::add_button(Node& parent, std::string_view classes, std::string_view part,
                              std::string_view icon, void (*click)(void*, const Event&)) {
    Node& button = add(parent, "View", classes, part);
    button.set_role(AriaRole::Button);
    button.set_focusable(true);
    (void)button.bind_event(EventType::Click, click, this);
    if (!icon.empty()) {
        Node& image = add(button, "Path", "tmed-icon");
        ignore_presses(image);
        (void)image.set_aria(AriaKey::Hidden, "true");
        set_icon(button, icon);
    }
    return button;
}

void MediaChrome::set_icon(Node& button, std::string_view asset) {
    PaintData paint;
    paint.kind = PaintKind::Vector;
    paint.vector_mut().asset = asset;
    paint.vector_mut().tint_current_color = true;
    button.children().front()->set_paint_data(std::move(paint));
}

void MediaChrome::build(Node& host) {
    release();
    host_ = &host;
    // The new nodes borrow nothing yet; the next `sync` writes every value again.
    for (Text* text :
         {&play_label_, &seek_label_, &seek_max_, &seek_min_, &seek_now_, &seek_text_, &mute_label_,
          &volume_label_, &volume_now_, &fullscreen_label_, &live_label_, &retry_label_}) {
        text->value.reset();
    }
    auto sentinel = std::make_unique<Sentinel>(g_next_node_id++, *this);
    sentinel->set_element_kind("View");
    sentinel->set_visible(false);
    (void)sentinel->set_inline_style_text("display", "none");
    sentinel_ = sentinel.get();
    (void)host.add_child(std::move(sentinel));
    host.set_focusable(true);
    (void)host.bind_event(EventType::KeyDown, &MediaChrome::on_key, this);

    if (kind_ == MediaElementKind::Video) {
        surface_ = &add(host, "View", "tmed-surface", "surface");
        poster_ = &add(host, "Image", "tmed-poster", "poster");
        poster_->set_pointer_events(false);
        poster_->set_role(AriaRole::Presentation);
        set_poster(std::exchange(poster_src_, {}), std::exchange(poster_fit_, {}));
    }
    error_ = &add(host, "View", "tmed-error", "error");
    error_->set_role(AriaRole::Alert);
    error_text_ = &add(*error_, "Text", "tmed-error-text");
    retry_ = &add_button(*error_, "tmed-btn tmed-retry", {}, {}, [](void* self, const Event&) {
        static_cast<MediaChrome*>(self)->actions_->retry();
    });
    (void)add(*retry_, "Text", "tmed-label");
    build_controls(host);
    sync(MediaChromeState{}, strings_);
}

void MediaChrome::build_controls(Node& host) {
    controls_ = &add(host, "View", "tmed-controls", "controls");
    play_ = &add_button(*controls_, "tmed-btn", "play-button", "vector/tmed/play.svg",
                        [](void* self, const Event&) {
                            static_cast<MediaChrome*>(self)->actions_->toggle_playing();
                        });
    seek_ = &add(*controls_, "View", "tmed-slider tmed-seek", "seek-bar");
    seek_->set_role(AriaRole::Slider);
    seek_->set_focusable(true);
    Node& track = add(*seek_, "View", "tmed-track");
    seek_buffered_ = &add(track, "View", "tmed-buffered");
    seek_fill_ = &add(track, "View", "tmed-fill");
    seek_thumb_ = &add(*seek_, "View", "tmed-thumb", "seek-thumb");
    for (Node* const part : {&track, seek_buffered_, seek_fill_, seek_thumb_}) {
        ignore_presses(*part);
    }
    for (const EventType type : {EventType::PointerDown, EventType::PointerMove,
                                 EventType::PointerUp, EventType::PointerCancel}) {
        (void)seek_->bind_event(type, &MediaChrome::on_seek_pointer, this);
    }
    time_ = &add(*controls_, "Text", "tmed-time", "time");
    live_latency_ = &add(*controls_, "Text", "tmed-time", "live-latency");
    live_ = &add_button(
        *controls_, "tmed-btn tmed-live", "live-button", {},
        [](void* self, const Event&) { static_cast<MediaChrome*>(self)->actions_->go_live(); });
    (void)add(*live_, "Text", "tmed-label");
    Node& group = add(*controls_, "View", "tmed-volume", "volume");
    mute_ =
        &add_button(group, "tmed-btn", {}, "vector/tmed/volume.svg", [](void* self, const Event&) {
            static_cast<MediaChrome*>(self)->actions_->toggle_muted();
        });
    volume_ = &add(group, "View", "tmed-slider tmed-volume-bar");
    volume_->set_role(AriaRole::Slider);
    volume_->set_focusable(true);
    (void)volume_->set_aria(AriaKey::ValueMin, "0");
    (void)volume_->set_aria(AriaKey::ValueMax, "100");
    Node& volume_track = add(*volume_, "View", "tmed-track");
    volume_fill_ = &add(volume_track, "View", "tmed-fill");
    ignore_presses(volume_track);
    ignore_presses(*volume_fill_);
    for (const EventType type : {EventType::PointerDown, EventType::PointerMove,
                                 EventType::PointerUp, EventType::PointerCancel}) {
        (void)volume_->bind_event(type, &MediaChrome::on_volume_pointer, this);
    }
    if (kind_ == MediaElementKind::Video) {
        fullscreen_ =
            &add_button(*controls_, "tmed-btn", "fullscreen-button", "vector/tmed/fullscreen.svg",
                        [](void* self, const Event&) {
                            static_cast<MediaChrome*>(self)->actions_->toggle_fullscreen();
                        });
    }
}

void MediaChrome::set_poster(std::string_view src, std::string_view fit) {
    std::string next(src);
    const bool changed = next != poster_src_ || fit != poster_fit_;
    std::string previous = std::exchange(poster_src_, std::move(next));
    poster_fit_ = std::string(fit);
    if (poster_ == nullptr || !changed) {
        return;
    }
    if (poster_src_.empty()) {
        poster_->clear_paint_data();
    } else {
        PaintData paint;
        paint.kind = PaintKind::Image;
        paint.image_mut().fit = paint::image_fit_of(poster_fit_).value_or(paint::ImageFit::Contain);
        poster_->set_paint_data(std::move(paint));
        paint::apply_image_src(*poster_, poster_src_);
    }
    show(poster_, !shown_.picture && !poster_src_.empty());
}

} // namespace tessera::ui::media
