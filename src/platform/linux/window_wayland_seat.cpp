// SPDX-License-Identifier: MIT
//
// wl_seat input of the Wayland window backend. See window_wayland_seat.hpp.

#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/ui/key_code.hpp"
#include "window_wayland_input_translation.hpp"
#include "window_wayland_seat.hpp"

#include <algorithm>
#include <array>
#include <unistd.h>
#include <wayland-client.h>

namespace tessera::hal::detail {
namespace {

// wl_seat 5 is where wl_pointer.frame and axis_stop appear, and where wl_seat.release exists; the
// backend needs nothing newer.
constexpr std::uint32_t kSeatVersion = 5;
constexpr std::uint32_t kReleaseSince = 3; // wl_pointer/wl_keyboard.release
constexpr float kActivePressure = 0.5F;

std::uint32_t button_bit(ui::PointerButton button) {
    return 1U << static_cast<std::uint32_t>(button);
}

} // namespace

struct WaylandSeatCallbacks {
    static WaylandSeat& self(void* data) {
        return *static_cast<WaylandSeat*>(data);
    }

    static void capabilities(void* data, wl_seat*, std::uint32_t caps) {
        self(data).on_capabilities(caps);
    }
    static void name(void*, wl_seat*, const char*) {}

    static void pointer_enter(void* data, wl_pointer*, std::uint32_t serial, wl_surface*,
                              wl_fixed_t x, wl_fixed_t y) {
        self(data).on_pointer_enter(serial, wl_fixed_to_double(x), wl_fixed_to_double(y));
    }
    static void pointer_leave(void* data, wl_pointer*, std::uint32_t, wl_surface*) {
        self(data).on_pointer_leave();
    }
    static void pointer_motion(void* data, wl_pointer*, std::uint32_t, wl_fixed_t x, wl_fixed_t y) {
        self(data).on_pointer_motion(wl_fixed_to_double(x), wl_fixed_to_double(y));
    }
    static void pointer_button(void* data, wl_pointer*, std::uint32_t, std::uint32_t,
                               std::uint32_t code, std::uint32_t state) {
        self(data).on_pointer_button(code, state == WL_POINTER_BUTTON_STATE_PRESSED);
    }
    static void pointer_axis(void* data, wl_pointer*, std::uint32_t, std::uint32_t axis,
                             wl_fixed_t value) {
        self(data).on_pointer_axis(axis, wl_fixed_to_double(value));
    }
    static void pointer_frame(void*, wl_pointer*) {}
    static void pointer_axis_source(void*, wl_pointer*, std::uint32_t) {}
    static void pointer_axis_stop(void*, wl_pointer*, std::uint32_t, std::uint32_t) {}
    static void pointer_axis_discrete(void*, wl_pointer*, std::uint32_t, std::int32_t) {}

    // The keymap fd is owned by the client and is closed here whether or not xkbcommon read it.
    static void keymap(void* data, wl_keyboard*, std::uint32_t format, std::int32_t fd,
                       std::uint32_t size) {
        self(data).on_keymap(format, fd, size);
        if (fd >= 0) {
            ::close(fd);
        }
    }
    static void keyboard_enter(void* data, wl_keyboard*, std::uint32_t, wl_surface*, wl_array*) {
        self(data).on_keyboard_enter();
    }
    static void keyboard_leave(void* data, wl_keyboard*, std::uint32_t, wl_surface*) {
        self(data).on_keyboard_leave();
    }
    static void key(void* data, wl_keyboard*, std::uint32_t, std::uint32_t, std::uint32_t code,
                    std::uint32_t state) {
        self(data).on_key(code, state == WL_KEYBOARD_KEY_STATE_PRESSED);
    }
    static void modifiers(void* data, wl_keyboard*, std::uint32_t, std::uint32_t depressed,
                          std::uint32_t latched, std::uint32_t locked, std::uint32_t group) {
        self(data).on_modifiers(depressed, latched, locked, group);
    }
    static void repeat_info(void* data, wl_keyboard*, std::int32_t rate, std::int32_t delay) {
        self(data).repeater_.configure(rate, delay);
    }

    // A wl_touch frame groups simultaneous changes; each change is queued as it arrives, so the
    // frame carries no extra information for the queue.
    static void touch_down(void* data, wl_touch*, std::uint32_t, std::uint32_t, wl_surface*,
                           std::int32_t id, wl_fixed_t x, wl_fixed_t y) {
        self(data).on_touch(x11::TouchPhase::Begin, id, wl_fixed_to_double(x),
                            wl_fixed_to_double(y));
    }
    static void touch_up(void* data, wl_touch*, std::uint32_t, std::uint32_t, std::int32_t id) {
        self(data).on_touch(x11::TouchPhase::End, id, 0.0, 0.0);
    }
    static void touch_motion(void* data, wl_touch*, std::uint32_t, std::int32_t id, wl_fixed_t x,
                             wl_fixed_t y) {
        self(data).on_touch(x11::TouchPhase::Update, id, wl_fixed_to_double(x),
                            wl_fixed_to_double(y));
    }
    static void touch_frame(void*, wl_touch*) {}
    static void touch_cancel(void* data, wl_touch*) {
        self(data).on_touch_cancel();
    }
    static void touch_shape(void*, wl_touch*, std::int32_t, wl_fixed_t, wl_fixed_t) {}
    static void touch_orientation(void*, wl_touch*, std::int32_t, wl_fixed_t) {}
};

namespace {

// The listener structs gain members in newer protocol versions; value-initialising and assigning
// the ones this backend speaks keeps the build independent of the installed libwayland version.
const wl_seat_listener kSeatListener = [] {
    wl_seat_listener listener{};
    listener.capabilities = WaylandSeatCallbacks::capabilities;
    listener.name = WaylandSeatCallbacks::name;
    return listener;
}();

const wl_pointer_listener kPointerListener = [] {
    wl_pointer_listener listener{};
    listener.enter = WaylandSeatCallbacks::pointer_enter;
    listener.leave = WaylandSeatCallbacks::pointer_leave;
    listener.motion = WaylandSeatCallbacks::pointer_motion;
    listener.button = WaylandSeatCallbacks::pointer_button;
    listener.axis = WaylandSeatCallbacks::pointer_axis;
    listener.frame = WaylandSeatCallbacks::pointer_frame;
    listener.axis_source = WaylandSeatCallbacks::pointer_axis_source;
    listener.axis_stop = WaylandSeatCallbacks::pointer_axis_stop;
    listener.axis_discrete = WaylandSeatCallbacks::pointer_axis_discrete;
    return listener;
}();

const wl_keyboard_listener kKeyboardListener = [] {
    wl_keyboard_listener listener{};
    listener.keymap = WaylandSeatCallbacks::keymap;
    listener.enter = WaylandSeatCallbacks::keyboard_enter;
    listener.leave = WaylandSeatCallbacks::keyboard_leave;
    listener.key = WaylandSeatCallbacks::key;
    listener.modifiers = WaylandSeatCallbacks::modifiers;
    listener.repeat_info = WaylandSeatCallbacks::repeat_info;
    return listener;
}();

const wl_touch_listener kTouchListener = [] {
    wl_touch_listener listener{};
    listener.down = WaylandSeatCallbacks::touch_down;
    listener.up = WaylandSeatCallbacks::touch_up;
    listener.motion = WaylandSeatCallbacks::touch_motion;
    listener.frame = WaylandSeatCallbacks::touch_frame;
    listener.cancel = WaylandSeatCallbacks::touch_cancel;
    listener.shape = WaylandSeatCallbacks::touch_shape;
    listener.orientation = WaylandSeatCallbacks::touch_orientation;
    return listener;
}();

} // namespace

WaylandSeat::~WaylandSeat() {
    destroy();
}

void WaylandSeat::bind(wl_registry* registry, std::uint32_t name, std::uint32_t version) {
    if (seat_ != nullptr || registry == nullptr) {
        return;
    }
    version_ = std::min(version, kSeatVersion);
    seat_ = static_cast<wl_seat*>(wl_registry_bind(registry, name, &wl_seat_interface, version_));
    if (seat_ != nullptr) {
        wl_seat_add_listener(seat_, &kSeatListener, this);
    }
}

bool WaylandSeat::pending() const {
    return queue_ != nullptr && !queue_->empty();
}

void WaylandSeat::on_capabilities(std::uint32_t capabilities) {
    const bool want_pointer = (capabilities & WL_SEAT_CAPABILITY_POINTER) != 0;
    if (want_pointer && pointer_ == nullptr) {
        pointer_ = wl_seat_get_pointer(seat_);
        if (pointer_ != nullptr) {
            wl_pointer_add_listener(pointer_, &kPointerListener, this);
            cursor_.attach_pointer(pointer_);
        }
    } else if (!want_pointer && pointer_ != nullptr) {
        drop_pointer();
    }
    const bool want_keyboard = (capabilities & WL_SEAT_CAPABILITY_KEYBOARD) != 0;
    if (want_keyboard && keyboard_ == nullptr) {
        keyboard_ = wl_seat_get_keyboard(seat_);
        if (keyboard_ != nullptr) {
            wl_keyboard_add_listener(keyboard_, &kKeyboardListener, this);
        }
    } else if (!want_keyboard && keyboard_ != nullptr) {
        drop_keyboard();
    }
    const bool want_touch = (capabilities & WL_SEAT_CAPABILITY_TOUCH) != 0;
    if (want_touch && touch_ == nullptr) {
        touch_ = wl_seat_get_touch(seat_);
        if (touch_ != nullptr) {
            wl_touch_add_listener(touch_, &kTouchListener, this);
        }
    } else if (!want_touch && touch_ != nullptr) {
        drop_touch();
    }
}

void WaylandSeat::drop_touch() noexcept {
    on_touch_cancel();
    if (version_ >= kReleaseSince) {
        wl_touch_release(touch_);
    } else {
        wl_touch_destroy(touch_);
    }
    touch_ = nullptr;
}

void WaylandSeat::drop_pointer() noexcept {
    cancel_pointer();
    cursor_.detach_pointer();
    if (version_ >= kReleaseSince) {
        wl_pointer_release(pointer_);
    } else {
        wl_pointer_destroy(pointer_);
    }
    pointer_ = nullptr;
    has_last_ = false;
}

void WaylandSeat::drop_keyboard() noexcept {
    if (version_ >= kReleaseSince) {
        wl_keyboard_release(keyboard_);
    } else {
        wl_keyboard_destroy(keyboard_);
    }
    keyboard_ = nullptr;
    modifiers_ = ui::Modifier::None;
    repeater_.cancel();
    xkb_.clear(); // the next keyboard sends its own keymap
}

void WaylandSeat::destroy() noexcept {
    if (pointer_ != nullptr) {
        drop_pointer();
    }
    if (keyboard_ != nullptr) {
        drop_keyboard();
    }
    if (touch_ != nullptr) {
        drop_touch();
    }
    cursor_.destroy();
    if (seat_ != nullptr) {
        if (version_ >= kSeatVersion) {
            wl_seat_release(seat_);
        } else {
            wl_seat_destroy(seat_);
        }
        seat_ = nullptr;
    }
}

void WaylandSeat::push(ui::InputEvent event) const {
    if (queue_ != nullptr) {
        event.timestamp_s = steady_now_seconds();
        // A full queue sets its overflow flag; the application reports it.
        (void)queue_->push(event);
    }
}

ui::InputEvent WaylandSeat::pointer_event(ui::InputEventType type, double x, double y) {
    ui::InputEvent event;
    event.type = type;
    event.x = static_cast<float>(x);
    event.y = static_cast<float>(y);
    if (has_last_) {
        event.dx = event.x - last_x_;
        event.dy = event.y - last_y_;
    }
    last_x_ = event.x;
    last_y_ = event.y;
    has_last_ = true;
    event.modifiers = modifiers_;
    event.is_primary = true;
    event.pressure = buttons_down_ != 0 ? kActivePressure : 0.0F;
    return event;
}

void WaylandSeat::cancel_pointer() {
    if (buttons_down_ == 0) {
        return;
    }
    buttons_down_ = 0;
    ui::InputEvent event;
    event.type = ui::InputEventType::PointerCancel;
    event.x = last_x_;
    event.y = last_y_;
    event.is_primary = true;
    push(event);
}

void WaylandSeat::on_pointer_enter(std::uint32_t serial, double x, double y) {
    cursor_.on_enter(serial);
    // Entering is a position, not a press: the first motion the scene sees is the enter point.
    has_last_ = false;
    push(pointer_event(ui::InputEventType::PointerMove, x, y));
}

void WaylandSeat::on_pointer_leave() {
    cursor_.on_leave();
    cancel_pointer();
    has_last_ = false;
}

void WaylandSeat::on_pointer_motion(double x, double y) {
    push(pointer_event(ui::InputEventType::PointerMove, x, y));
}

void WaylandSeat::on_pointer_button(std::uint32_t code, bool pressed) {
    const ui::PointerButton button = wayland::button_from_evdev(code);
    const std::uint32_t bit = button_bit(button);
    if (pressed) {
        buttons_down_ |= bit;
        ui::InputEvent down = pointer_event(ui::InputEventType::PointerDown, last_x_, last_y_);
        down.button = button;
        push(down);
        return;
    }
    if ((buttons_down_ & bit) == 0) {
        return; // a release for a press this window never saw
    }
    buttons_down_ &= ~bit;
    ui::InputEvent up = pointer_event(ui::InputEventType::PointerUp, last_x_, last_y_);
    up.button = button;
    up.pressure = 0.0F;
    push(up);
}

void WaylandSeat::on_pointer_axis(std::uint32_t axis, double value) {
    ui::InputEvent wheel = pointer_event(ui::InputEventType::Wheel, last_x_, last_y_);
    const float notches = wayland::notches_from_axis(value);
    wheel.dx = axis == wayland::kAxisHorizontal ? notches : 0.0F;
    wheel.dy = axis == wayland::kAxisVertical ? notches : 0.0F;
    push(wheel);
}

void WaylandSeat::on_touch(x11::TouchPhase phase, std::int32_t id, double x, double y) {
    ui::InputEvent event;
    float fx = static_cast<float>(x);
    float fy = static_cast<float>(y);
    if (phase == x11::TouchPhase::End) {
        // wl_touch.up carries no position: the contact ends where it last was.
        (void)touches_.position(0, static_cast<std::uint32_t>(id), fx, fy);
    }
    if (touches_.feed(phase, 0, static_cast<std::uint32_t>(id), fx, fy, event) ==
        x11::TouchResult::Emitted) {
        event.modifiers = modifiers_;
        push(event);
    }
}

void WaylandSeat::on_touch_cancel() {
    std::array<ui::InputEvent, x11::kMaxTouchContacts> cancellations{};
    const std::size_t count = touches_.cancel_device(0, cancellations.data(), cancellations.size());
    for (std::size_t i = 0; i < std::min(count, cancellations.size()); ++i) {
        push(cancellations[i]);
    }
}

void WaylandSeat::on_keyboard_enter() {
    ui::InputEvent focus;
    focus.type = ui::InputEventType::Focus;
    push(focus);
}

void WaylandSeat::on_keyboard_leave() {
    repeater_.cancel();
    cancel_pointer();
    ui::InputEvent blur;
    blur.type = ui::InputEventType::Blur;
    push(blur);
}

void WaylandSeat::on_keymap(std::uint32_t format, int fd, std::uint32_t size) {
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
        xkb_.clear(); // NO_KEYMAP: the scancode map applies
        return;
    }
    // A keymap that cannot be compiled keeps the previous one, or the scancode fallback.
    if (xkb_.load_from_fd(fd, size)) {
        (void)xkb_.load_compose_from_environment();
    }
}

ui::KeyCode WaylandSeat::key_for(std::uint32_t code) const {
    ui::KeyCode key = xkb_.loaded() ? xkb_.layout_key(code) : ui::key::kUnknown;
    // A layout key with no ui::KeyCode (non-Latin letters) falls back to its physical position so
    // shortcuts such as Ctrl+C keep working on every layout.
    return key != ui::key::kUnknown ? key : wayland::key_from_evdev(code);
}

void WaylandSeat::push_key_down(std::uint32_t code, bool repeat) {
    ui::InputEvent event;
    event.type = ui::InputEventType::KeyDown;
    event.key = key_for(code);
    event.modifiers = modifiers_;
    event.repeat = repeat;
    push(event);
}

void WaylandSeat::push_text(const XkbTyped& typed) {
    // Shortcut chords type nothing: Ctrl/Alt/Super+key is a command, not text.
    const ui::Modifier kChord = ui::Modifier::Control | ui::Modifier::Alt | ui::Modifier::Meta;
    if ((static_cast<int>(modifiers_) & static_cast<int>(kChord)) != 0) {
        return;
    }
    constexpr std::uint32_t kFirstPrintable = 0x20;
    constexpr std::uint32_t kDeleteCharacter = 0x7F;
    for (std::size_t i = 0; i < typed.count; ++i) {
        const std::uint32_t codepoint = typed.codepoints[i];
        if (codepoint < kFirstPrintable || codepoint == kDeleteCharacter) {
            continue; // control characters arrive as key events instead
        }
        ui::InputEvent text;
        text.type = ui::InputEventType::Text;
        text.text_codepoint = codepoint;
        text.modifiers = modifiers_;
        push(text);
    }
}

void WaylandSeat::on_key(std::uint32_t code, bool pressed) {
    if (!pressed) {
        ui::InputEvent event;
        event.type = ui::InputEventType::KeyUp;
        event.key = key_for(code);
        event.modifiers = modifiers_;
        push(event);
        repeater_.release(code);
        return;
    }
    push_key_down(code, false);
    const XkbTyped typed = xkb_.loaded() ? xkb_.type(code) : XkbTyped{};
    push_text(typed);
    // With a keymap it decides which keys repeat; without one, everything but modifiers and locks.
    const ui::KeyCode key = key_for(code);
    const bool modifier_key = key == ui::key::kShift || key == ui::key::kControl ||
                              key == ui::key::kAlt || key == ui::key::kMeta ||
                              key == ui::key::kCapsLock;
    if (xkb_.loaded() ? xkb_.repeats(code) : !modifier_key) {
        repeat_text_ = typed;
        repeater_.press(code, steady_now_seconds());
    }
}

void WaylandSeat::tick() {
    const int due = repeater_.take_due(steady_now_seconds());
    for (int i = 0; i < due; ++i) {
        push_key_down(repeater_.code(), true);
        push_text(repeat_text_);
    }
}

void WaylandSeat::on_modifiers(std::uint32_t depressed, std::uint32_t latched, std::uint32_t locked,
                               std::uint32_t group) {
    modifiers_ = xkb_.loaded() ? xkb_.update_modifiers(depressed, latched, locked, group)
                               : wayland::modifiers_from_xkb_mask(depressed | latched | locked);
}

} // namespace tessera::hal::detail
