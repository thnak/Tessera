// SPDX-License-Identifier: MIT
//
// zwp_text_input_v3 IME of the Wayland window backend. See window_wayland_text_input.hpp.

#include "tessera/hal/timer/steady_time.hpp"
#include "window_wayland_text_input.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string_view>
#include <wayland-client.h>

#ifdef TESSERA_HAS_WAYLAND_TEXT_INPUT
#include "text-input-unstable-v3-client-protocol.h"
#endif

namespace tessera::hal::detail {
#ifdef TESSERA_HAS_WAYLAND_TEXT_INPUT

namespace {

// A UTF-8 continuation byte (10xxxxxx) never starts a character.
bool is_continuation(char byte) {
    return (static_cast<unsigned char>(byte) & 0xC0U) == 0x80U;
}

// The pre-edit state machine takes the caret as a character index; the protocol sends bytes. A
// hidden caret (-1) or one past the end maps to "at the end".
std::uint32_t caret_characters(const std::string& preedit, std::int32_t cursor_begin) {
    if (cursor_begin < 0 || static_cast<std::size_t>(cursor_begin) > preedit.size()) {
        return std::numeric_limits<std::uint32_t>::max();
    }
    std::uint32_t characters = 0;
    for (std::size_t index = 0; index < static_cast<std::size_t>(cursor_begin); ++index) {
        if (!is_continuation(preedit[index])) {
            ++characters;
        }
    }
    return characters;
}

} // namespace

struct WaylandTextInputCallbacks {
    static WaylandTextInput& self(void* data) {
        return *static_cast<WaylandTextInput*>(data);
    }
    static void enter(void* data, zwp_text_input_v3*, wl_surface*) {
        self(data).on_enter();
    }
    static void leave(void* data, zwp_text_input_v3*, wl_surface*) {
        self(data).on_leave();
    }
    static void preedit_string(void* data, zwp_text_input_v3*, const char* text,
                               std::int32_t cursor_begin, std::int32_t) {
        self(data).on_preedit(text, cursor_begin);
    }
    static void commit_string(void* data, zwp_text_input_v3*, const char* text) {
        self(data).on_commit(text);
    }
    static void delete_surrounding_text(void* data, zwp_text_input_v3*, std::uint32_t before,
                                        std::uint32_t after) {
        self(data).on_delete(before, after);
    }
    static void done(void* data, zwp_text_input_v3*, std::uint32_t) {
        // The serial is not compared: a stale done still carries text the user typed, and dropping
        // it would lose input. A stale delete is the one hazard: its byte counts were computed
        // against surrounding text this client may have moved on from, so the app clamps them.
        self(data).on_done();
    }
};

namespace {

const zwp_text_input_v3_listener kListener = [] {
    zwp_text_input_v3_listener listener{};
    listener.enter = WaylandTextInputCallbacks::enter;
    listener.leave = WaylandTextInputCallbacks::leave;
    listener.preedit_string = WaylandTextInputCallbacks::preedit_string;
    listener.commit_string = WaylandTextInputCallbacks::commit_string;
    listener.delete_surrounding_text = WaylandTextInputCallbacks::delete_surrounding_text;
    listener.done = WaylandTextInputCallbacks::done;
    return listener;
}();

} // namespace

WaylandTextInput::~WaylandTextInput() {
    destroy();
}

void WaylandTextInput::bind_manager(wl_registry* registry, std::uint32_t name,
                                    std::uint32_t version) {
    if (manager_ != nullptr || registry == nullptr) {
        return;
    }
    (void)version; // version 1 is the only one that exists
    manager_ = static_cast<zwp_text_input_manager_v3*>(
        wl_registry_bind(registry, name, &zwp_text_input_manager_v3_interface, 1));
}

void WaylandTextInput::attach_seat(wl_seat* seat) {
    if (manager_ == nullptr || seat == nullptr || input_ != nullptr) {
        return;
    }
    input_ = zwp_text_input_manager_v3_get_text_input(manager_, seat);
    if (input_ != nullptr) {
        zwp_text_input_v3_add_listener(input_, &kListener, this);
    }
}

void WaylandTextInput::set_cursor_rect(float x, float y, float width, float height) {
    const auto left = static_cast<std::int32_t>(std::floor(x));
    const auto top = static_cast<std::int32_t>(std::floor(y));
    rect_ = Rect{left, top, static_cast<std::int32_t>(std::ceil(x + width)) - left,
                 static_cast<std::int32_t>(std::ceil(y + height)) - top};
    has_rect_ = true;
    if (enabled_ && input_ != nullptr && !(rect_ == sent_rect_)) {
        send_cursor_rect();
        zwp_text_input_v3_commit(input_);
    }
}

void WaylandTextInput::send_cursor_rect() {
    zwp_text_input_v3_set_cursor_rectangle(input_, rect_.x, rect_.y, rect_.width, rect_.height);
    sent_rect_ = rect_;
}

void WaylandTextInput::set_surrounding(const std::string& text, std::uint32_t cursor,
                                       std::uint32_t anchor) {
    const std::size_t size = text.size();
    std::size_t begin = 0;
    std::size_t end = size;
    if (size > hal::kMaxSurroundingTextBytes) {
        // A window of at most 4000 bytes around the caret, cut on character boundaries.
        const std::size_t half = hal::kMaxSurroundingTextBytes / 2;
        begin = cursor > half ? cursor - half : 0;
        while (begin < size && is_continuation(text[begin])) {
            ++begin;
        }
        end = std::min(size, begin + hal::kMaxSurroundingTextBytes);
        while (end > begin && end < size && is_continuation(text[end])) {
            --end;
        }
    }
    const auto clamp = [&](std::uint32_t offset) {
        return static_cast<std::uint32_t>(std::clamp<std::size_t>(offset, begin, end) - begin);
    };
    surrounding_.assign(text, begin, end - begin);
    surrounding_cursor_ = clamp(cursor);
    surrounding_anchor_ = clamp(anchor);
    has_surrounding_ = true;
    if (enabled_ && input_ != nullptr) {
        if (send_surrounding()) {
            zwp_text_input_v3_commit(input_);
        }
    }
}

bool WaylandTextInput::send_surrounding() {
    if (surrounding_sent_ && sent_surrounding_ == surrounding_ &&
        sent_cursor_ == surrounding_cursor_ && sent_anchor_ == surrounding_anchor_) {
        return false;
    }
    zwp_text_input_v3_set_surrounding_text(input_, surrounding_.c_str(),
                                           static_cast<std::int32_t>(surrounding_cursor_),
                                           static_cast<std::int32_t>(surrounding_anchor_));
    zwp_text_input_v3_set_text_change_cause(
        input_, input_method_edit_ ? ZWP_TEXT_INPUT_V3_CHANGE_CAUSE_INPUT_METHOD
                                   : ZWP_TEXT_INPUT_V3_CHANGE_CAUSE_OTHER);
    input_method_edit_ = false;
    sent_surrounding_ = surrounding_;
    sent_cursor_ = surrounding_cursor_;
    sent_anchor_ = surrounding_anchor_;
    surrounding_sent_ = true;
    return true;
}

void WaylandTextInput::set_purpose(hal::TextInputPurpose purpose) {
    if (purpose == purpose_) {
        return;
    }
    purpose_ = purpose;
    if (enabled_ && input_ != nullptr) {
        send_content_type();
        zwp_text_input_v3_commit(input_);
    }
}

void WaylandTextInput::send_content_type() {
    std::uint32_t hint = ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE;
    std::uint32_t purpose = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL;
    switch (purpose_) {
    case hal::TextInputPurpose::Normal:
        break;
    case hal::TextInputPurpose::Password:
        purpose = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD;
        hint = ZWP_TEXT_INPUT_V3_CONTENT_HINT_SENSITIVE_DATA |
               ZWP_TEXT_INPUT_V3_CONTENT_HINT_HIDDEN_TEXT;
        break;
    case hal::TextInputPurpose::Number:
        purpose = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NUMBER;
        break;
    case hal::TextInputPurpose::Email:
        purpose = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_EMAIL;
        break;
    case hal::TextInputPurpose::Url:
        purpose = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_URL;
        break;
    case hal::TextInputPurpose::Phone:
        purpose = ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PHONE;
        break;
    }
    zwp_text_input_v3_set_content_type(input_, hint, purpose);
}

void WaylandTextInput::send_enable() {
    zwp_text_input_v3_enable(input_);
    // Enable resets the compositor-side state, so everything is resent.
    send_content_type();
    if (has_surrounding_) {
        surrounding_sent_ = false;
        (void)send_surrounding();
    }
    if (has_rect_) {
        send_cursor_rect();
    }
    zwp_text_input_v3_commit(input_);
}

void WaylandTextInput::on_enter() {
    if (input_ == nullptr) {
        return;
    }
    enabled_ = true;
    send_enable();
}

void WaylandTextInput::on_leave() {
    pending_preedit_.clear();
    pending_commit_.clear();
    pending_cursor_begin_ = -1;
    pending_delete_before_ = 0;
    pending_delete_after_ = 0;
    if (input_ != nullptr && enabled_) {
        zwp_text_input_v3_disable(input_);
        zwp_text_input_v3_commit(input_);
    }
    enabled_ = false;
    // A pre-edit the method never committed dies with the focus: closed, not committed.
    push_all(composition_.cancel());
}

void WaylandTextInput::on_preedit(const char* text, std::int32_t cursor_begin) {
    pending_preedit_ = text != nullptr ? text : "";
    pending_cursor_begin_ = cursor_begin;
}

void WaylandTextInput::on_commit(const char* text) {
    pending_commit_ = text != nullptr ? text : "";
}

void WaylandTextInput::on_delete(std::uint32_t before, std::uint32_t after) {
    pending_delete_before_ = before;
    pending_delete_after_ = after;
}

void WaylandTextInput::on_done() {
    // The protocol's order: the old pre-edit goes, text around the caret is deleted, the committed
    // text lands, then the new pre-edit shows. An empty batch pre-edit means "no pre-edit", so a
    // composition in progress ends.
    const bool committed = !pending_commit_.empty();
    const bool deleted = pending_delete_before_ != 0 || pending_delete_after_ != 0;
    if (deleted) {
        ui::InputEvent event;
        event.type = ui::InputEventType::DeleteSurrounding;
        event.selection_start = pending_delete_before_;
        event.selection_end = pending_delete_after_;
        push(event);
    }
    input_method_edit_ = input_method_edit_ || committed || deleted;
    if (committed) {
        push_committed(pending_commit_);
    }
    if (composition_.composing() && (committed || pending_preedit_.empty())) {
        push_all(composition_.cancel());
    }
    if (!pending_preedit_.empty()) {
        push_all(composition_.update(pending_preedit_,
                                     caret_characters(pending_preedit_, pending_cursor_begin_)));
    }
    pending_preedit_.clear();
    pending_commit_.clear();
    pending_cursor_begin_ = -1;
    pending_delete_before_ = 0;
    pending_delete_after_ = 0;
}

void WaylandTextInput::push(ui::InputEvent event) const {
    if (queue_ != nullptr) {
        event.timestamp_s = steady_now_seconds();
        (void)queue_->push(event);
    }
}

void WaylandTextInput::push_all(const hal::x11::CompositionOutput& output) const {
    for (std::size_t index = 0; index < output.count; ++index) {
        push(output.events[index]);
    }
}

void WaylandTextInput::push_committed(const std::string& text) const {
    // A commit longer than one event can carry is split on character boundaries, never truncated.
    std::size_t offset = 0;
    while (offset < text.size()) {
        std::size_t length = std::min(ui::kMaxEditTextBytes, text.size() - offset);
        while (length > 1 && offset + length < text.size() &&
               is_continuation(text[offset + length])) {
            --length;
        }
        ui::InputEvent event;
        event.type = ui::InputEventType::EditText;
        event.text_size = static_cast<std::uint32_t>(length);
        std::copy_n(text.data() + offset, length, event.text.begin());
        event.selection_start = event.text_size;
        event.selection_end = event.text_size;
        push(event);
        offset += length;
    }
}

void WaylandTextInput::destroy() noexcept {
    if (input_ != nullptr) {
        zwp_text_input_v3_destroy(input_);
        input_ = nullptr;
    }
    if (manager_ != nullptr) {
        zwp_text_input_manager_v3_destroy(manager_);
        manager_ = nullptr;
    }
    enabled_ = false;
}

#else // !TESSERA_HAS_WAYLAND_TEXT_INPUT: wayland-protocols without text-input-v3

WaylandTextInput::~WaylandTextInput() = default;
void WaylandTextInput::bind_manager(wl_registry*, std::uint32_t, std::uint32_t) {}
void WaylandTextInput::attach_seat(wl_seat*) {}
void WaylandTextInput::set_cursor_rect(float, float, float, float) {}
void WaylandTextInput::set_surrounding(const std::string&, std::uint32_t, std::uint32_t) {}
void WaylandTextInput::set_purpose(hal::TextInputPurpose) {}
void WaylandTextInput::destroy() noexcept {}

#endif

} // namespace tessera::hal::detail
