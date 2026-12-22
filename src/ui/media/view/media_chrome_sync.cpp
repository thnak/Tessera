// SPDX-License-Identifier: MIT
//
// The live half of `MediaChrome`: player state to nodes, and keys and drags to actions.

#include "media_chrome.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

namespace tessera::ui::media {
namespace {

constexpr double kSeekStepSeconds = 5.0;
constexpr double kVolumeStep = 0.1;

// A percentage in steps of 0.1, so a playing seek bar restyles only when it moves by something a
// screen can show.
style::ComputedValue percent_of(double fraction) {
    const double tenths = std::round(std::clamp(fraction, 0.0, 1.0) * 1000.0) / 10.0;
    return style::ComputedValue::percent(static_cast<float>(tenths));
}

double fraction_of(double value, double start, double end) {
    const double span = end - start;
    return std::isfinite(span) && span > 0.0 ? std::clamp((value - start) / span, 0.0, 1.0) : 0.0;
}

void set_text(Node* node, std::string text) {
    if (node == nullptr) {
        return;
    }
    PaintData paint;
    paint.kind = PaintKind::Text;
    paint.wrap = PaintWrap::NoWrap;
    const std::size_t before = node->paint_data() ? node->paint_data()->text.size() : 0;
    const bool measure = before != text.size();
    paint.text = std::move(text);
    node->set_paint_data(std::move(paint));
    if (measure) {
        node->mark_dirty(Dirty::Layout); // a longer text needs a wider box
    }
}

void set_pressed(Node* node, bool pressed) {
    if (node != nullptr) {
        (void)node->set_aria(AriaKey::Pressed, pressed ? "true" : "false");
    }
}

// Where a pointer is on a slider, 0 to 1.
double pointer_fraction(const Node& slider, const Event& event) {
    const float width = slider.bounds().width;
    return width > 0.0F ? std::clamp(static_cast<double>(event.x / width), 0.0, 1.0) : 0.0;
}

std::string whole(double value) {
    return std::to_string(std::isfinite(value) ? std::llround(value) : 0LL);
}

} // namespace

std::string media_time_text(double seconds) {
    const long long total =
        std::isfinite(seconds) && seconds > 0.0 ? static_cast<long long>(seconds) : 0;
    const long long hours = total / 3600;
    const long long minutes = total / 60 % 60;
    char buffer[48];
    if (hours > 0) {
        (void)std::snprintf(buffer, sizeof buffer, "%lld:%02lld:%02lld", hours, minutes,
                            total % 60);
    } else {
        (void)std::snprintf(buffer, sizeof buffer, "%lld:%02lld", minutes, total % 60);
    }
    return buffer;
}

void MediaChrome::show(Node* node, bool visible) {
    if (node != nullptr) {
        node->set_visible(visible);
        // Hidden parts take no room in the control row.
        if (visible) {
            (void)node->remove_inline_style("display");
        } else {
            (void)node->set_inline_style_text("display", "none");
        }
    }
}

void MediaChrome::sync(const MediaChromeState& state, const MediaChromeStrings& strings) {
    shown_ = state;
    if (host_ == nullptr) {
        return;
    }
    if (&strings_ != &strings) {
        strings_ = strings;
    }
    if (surface_ != nullptr && state.width > 0 && state.height > 0) {
        (void)surface_->set_inline_style(
            style::PropertyId::AspectRatio,
            style::ComputedValue::number(static_cast<float>(state.width) /
                                         static_cast<float>(state.height)));
    }
    show(poster_, !state.picture && !poster_src_.empty());
    show(error_, state.failed);
    if (state.failed) {
        set_text(error_text_, strings.error);
    }
    set_text(retry_->children().front().get(), strings.retry);
    retry_label_.set(*retry_, AriaKey::Label, strings.retry);

    show(controls_, state.controls);
    if (!state.controls) {
        return;
    }
    // The style sheet fades the controls out over a picture that plays.
    controls_->set_class_name(
        kind_ == MediaElementKind::Video
            ? (state.playing ? "tmed-controls tmed-over tmed-playing" : "tmed-controls tmed-over")
            : "tmed-controls");
    play_label_.set(*play_, AriaKey::Label, strings.play);
    set_pressed(play_, state.playing);
    set_icon(*play_, state.playing ? "vector/tmed/pause.svg" : "vector/tmed/play.svg");
    sync_seek_bar(state, strings);
    show(live_, state.live);
    show(live_latency_, state.live);
    if (state.live) {
        set_text(live_->children().front().get(), strings.live);
        live_label_.set(*live_, AriaKey::Label, strings.live);
        set_pressed(live_, state.at_live_edge);
        set_text(live_latency_, "-" + media_time_text(state.live_latency));
    }
    sync_volume(state, strings);
    if (fullscreen_ != nullptr) {
        show(fullscreen_, state.can_fullscreen);
        fullscreen_label_.set(*fullscreen_, AriaKey::Label, strings.fullscreen);
        set_pressed(fullscreen_, state.fullscreen);
    }
}

void MediaChrome::sync_seek_bar(const MediaChromeState& state, const MediaChromeStrings& strings) {
    const double position = drag_ == Drag::Seek ? drag_position_ : state.position;
    const style::ComputedValue left =
        percent_of(fraction_of(position, state.seek_start, state.seek_end));
    (void)seek_fill_->set_inline_style(style::PropertyId::Width, left);
    (void)seek_thumb_->set_inline_style(style::PropertyId::Left, left);
    (void)seek_buffered_->set_inline_style(
        style::PropertyId::Width,
        percent_of(fraction_of(state.buffered, state.seek_start, state.seek_end)));
    seek_label_.set(*seek_, AriaKey::Label, strings.seek);
    seek_min_.set(*seek_, AriaKey::ValueMin, whole(state.seek_start));
    seek_max_.set(*seek_, AriaKey::ValueMax, whole(state.seek_end));
    seek_now_.set(*seek_, AriaKey::ValueNow, whole(std::floor(position)));
    const std::string at = media_time_text(position - state.seek_start);
    const std::string length = media_time_text(state.seek_end - state.seek_start);
    seek_text_.set(*seek_, AriaKey::ValueText, at + " " + strings.of + " " + length);
    show(time_, !state.live);
    set_text(time_, at + " / " + length);
}

void MediaChrome::sync_volume(const MediaChromeState& state, const MediaChromeStrings& strings) {
    const double heard = state.muted ? 0.0 : state.volume;
    mute_label_.set(*mute_, AriaKey::Label, strings.mute);
    set_pressed(mute_, state.muted);
    set_icon(*mute_, state.muted ? "vector/tmed/muted.svg" : "vector/tmed/volume.svg");
    volume_label_.set(*volume_, AriaKey::Label, strings.volume);
    volume_now_.set(*volume_, AriaKey::ValueNow, whole(heard * 100.0));
    (void)volume_fill_->set_inline_style(style::PropertyId::Width, percent_of(heard));
}

void MediaChrome::on_seek_pointer(void* self, const Event& event) {
    MediaChrome& chrome = *static_cast<MediaChrome*>(self);
    if (event.type == EventType::PointerCancel) {
        chrome.drag_ = Drag::None;
        chrome.sync_seek_bar(chrome.shown_, chrome.strings_);
        return;
    }
    if (event.type == EventType::PointerDown && event.button == PointerButton::Left) {
        chrome.drag_ = Drag::Seek;
    }
    if (chrome.drag_ != Drag::Seek) {
        return;
    }
    const MediaChromeState& shown = chrome.shown_;
    if (!(shown.seek_end > shown.seek_start) || !std::isfinite(shown.seek_end)) {
        chrome.drag_ = Drag::None; // nothing open to seek in
        return;
    }
    // The bar follows the pointer; the seek happens once, where it is let go: every seek makes a
    // decoder start again from a key frame.
    chrome.drag_position_ = shown.seek_start + pointer_fraction(*chrome.seek_, event) *
                                                   (shown.seek_end - shown.seek_start);
    if (event.type == EventType::PointerUp) {
        chrome.drag_ = Drag::None;
        chrome.actions_->seek_to(chrome.drag_position_);
        return;
    }
    chrome.sync_seek_bar(shown, chrome.strings_);
}

void MediaChrome::on_volume_pointer(void* self, const Event& event) {
    MediaChrome& chrome = *static_cast<MediaChrome*>(self);
    if (event.type == EventType::PointerDown && event.button == PointerButton::Left) {
        chrome.drag_ = Drag::Volume;
    }
    if (chrome.drag_ != Drag::Volume) {
        return;
    }
    if (event.type == EventType::PointerUp || event.type == EventType::PointerCancel) {
        chrome.drag_ = Drag::None;
        return;
    }
    chrome.actions_->change_volume(pointer_fraction(*chrome.volume_, event));
}

void MediaChrome::on_key(void* self, const Event& event) {
    MediaChrome& chrome = *static_cast<MediaChrome*>(self);
    if (chrome.shown_.controls && chrome.handle_key(event)) {
        event.prevent_default = true;
        event.stop_propagation();
    }
}

void MediaChrome::seek_by(double seconds) {
    if (shown_.seek_end > shown_.seek_start) {
        actions_->seek_to(
            std::clamp(shown_.position + seconds, shown_.seek_start, shown_.seek_end));
    }
}

bool MediaChrome::handle_key(const Event& event) {
    if (has_modifier(event.modifiers, Modifier::Control) ||
        has_modifier(event.modifiers, Modifier::Alt) ||
        has_modifier(event.modifiers, Modifier::Meta)) {
        return false;
    }
    const auto focused = [](const Node* node) {
        return node != nullptr && style::has_state(node->pseudo_state(), style::PseudoState::Focus);
    };
    switch (event.key) {
    case key::kSpace:
        // A focused button takes its own Space, as a click.
        if (focused(play_) || focused(mute_) || focused(fullscreen_) || focused(live_) ||
            focused(retry_)) {
            return false;
        }
        if (!event.repeat) {
            actions_->toggle_playing();
        }
        return true;
    case key::kArrowLeft:
    case key::kArrowRight: {
        const double direction = event.key == key::kArrowRight ? 1.0 : -1.0;
        if (focused(volume_)) {
            actions_->change_volume(shown_.volume + direction * kVolumeStep);
        } else {
            seek_by(direction * kSeekStepSeconds);
        }
        return true;
    }
    case key::kArrowUp:
        actions_->change_volume(shown_.volume + kVolumeStep);
        return true;
    case key::kArrowDown:
        actions_->change_volume(shown_.volume - kVolumeStep);
        return true;
    case key::kHome:
    case key::kEnd:
        if (!focused(seek_)) {
            return false;
        }
        actions_->seek_to(event.key == key::kHome ? shown_.seek_start : shown_.seek_end);
        return true;
    case 'M':
        if (!event.repeat) {
            actions_->toggle_muted();
        }
        return true;
    case 'F':
        if (!shown_.can_fullscreen) {
            return false;
        }
        if (!event.repeat) {
            actions_->toggle_fullscreen();
        }
        return true;
    default:
        return false;
    }
}

} // namespace tessera::ui::media
