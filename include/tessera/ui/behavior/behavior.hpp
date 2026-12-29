// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/event_payloads.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace tessera::hal {
class Clipboard;
}

namespace tessera::ui {
class InputRouter;
namespace behavior {
struct ContentHost;
class WindowTitleSink;
class MenuAimArbiter;
} // namespace behavior
namespace media {
class MediaHost;
} // namespace media
namespace layout {
class LayoutReadModel;
}
namespace accessibility {
class AnnouncementQueue;
}
namespace behavior {
class FileDialogHost;
}
} // namespace tessera::ui

// The behavior seam (ADR-064 item 7; docs/design/behavior-hooks.md section 5,
// docs/specs/behavior-hooks-v1.md section 8).
//
// A behavior is engine code, not generated code: a TSX `useFocusTrap(...)` call lowers to an IR
// `behaviors` entry, and the generated base only attaches, updates and detaches the instance. That
// keeps the rules testable headlessly through the scene and the manual clock, and keeps a behavior
// out of the code generator's hot path.
//
// The contract is deliberately small:
//
//   attach(Targets, Args)  every target ref holds a node; may allocate; registers listeners; may
//                          not invoke a callback.
//   update(Args)           the evaluated value options changed; no allocation; may not invoke a
//                          callback.
//   detach()               before the target node is destroyed, when a ref becomes empty, and at
//                          unmount; removes every registration; idempotent.
//   outputs()              the current outputs, read by the component after each dispatch.
//
// A behavior never sees a window handle or a swapchain (ADR-020) and reads time only through the
// runtime clock interface, so a `ManualClock` test is deterministic.
namespace tessera::ui::behavior {

// One target a behavior attaches to: the node a `useRef` resolved to. A behavior with two targets
// (a Popover takes `trigger` and `floating`) receives them in manifest order.
struct Targets {
    std::span<Node* const> nodes;

    [[nodiscard]] bool all_attached() const {
        for (const Node* node : nodes) {
            if (node == nullptr) {
                return false;
            }
        }
        return true;
    }
};

// The engine services a behavior may read. A behavior never holds a second pointer to the scene: it
// is handed the dispatch that owns the interaction state, so a detached node cannot be read and the
// behavior cannot outlive the scene it belongs to.
struct Services {
    // The scene's normalized interaction state (`hovered()`, `active()`, keyboard focus). Null in a
    // build that has no scene, which a behavior must treat as "nothing is pressed".
    InputRouter* router = nullptr;
    // The platform clipboard seam (`hal::Clipboard`). Null in a build that has none, which a
    // behavior must treat as "the clipboard is unavailable" rather than crashing.
    hal::Clipboard* clipboard = nullptr;
    // The last layout pass's boxes (`layout::LayoutReadModel`). Null in a build that has no layout,
    // which a measuring behavior must treat as "nothing is measured yet".
    const layout::LayoutReadModel* layout = nullptr;
    // The window's announcement queue (`accessibility::AnnouncementQueue`). Null in a build with no
    // accessibility bridge, which a behavior must treat as "nothing can be announced".
    accessibility::AnnouncementQueue* announcements = nullptr;
    // The window title seam (`useDocumentTitle`). Null on a host with no title, which a behavior
    // must treat as a no-op.
    WindowTitleSink* window_title = nullptr;
    // The current time in seconds, from the runtime clock interface. A behavior that needs a
    // deadline reads it here rather than calling a wall clock, so a `ManualClock` test is
    // deterministic (behavior-hooks-v1.md section 8 rule 4).
    double now_s = 0.0;
    // The host's wake-deadline sink (issue #1890): a behavior whose outputs expire on the runtime
    // clock requests the next absolute instant at which the host must tick the behaviors. The
    // host supplies one when it can park; null in a headless build, where a test drives `tick`
    // itself. A request never allocates and never invokes a callback.
    struct DeadlineSink {
        using RequestFn = void (*)(void* context, const void* owner, double at_s);
        RequestFn request = nullptr;
        void* context = nullptr;

        void request_deadline(const void* owner, double at_s) const {
            if (request != nullptr) {
                request(context, owner, at_s);
            }
        }
    };
    DeadlineSink deadline{};
    // What the window lends to `useFileDialog` (file_dialog_host.hpp). Null where no dialog can be
    // shown: the behavior then reports `failed`.
    FileDialogHost* file_dialogs = nullptr;
    // For a behavior whose callbacks come from outside an input dispatch (a dialog closing): the
    // owner runs the callbacks `handler_for_binding` names for `fired`, in order, then refreshes
    // the behaviors. The callbacks may destroy the behavior that called.
    struct DispatchSink {
        using RunFn = void (*)(void* context, std::span<const std::uint32_t> fired);
        RunFn run = nullptr;
        void* context = nullptr;
    };
    DispatchSink dispatch{};
    // The per-window sibling-aim table (`MenuAimArbiter`) the host supplies for `useMenuAim`; null
    // in a scene with no menu-aim coordination, in which case each behavior still runs standalone.
    MenuAimArbiter* menu_aim = nullptr;
    // What the window lends to `Video` and `AudioPlayer` (`media::MediaHost`). Null in a window
    // without one: a media element then shows its poster and an error.
    media::MediaHost* media = nullptr;
    // What the window lends to a `Lottie` element (`ContentHost`, content_host.hpp). Null in a
    // build whose host paints no hosted content: the element then reports an error.
    const ContentHost* content = nullptr;
};

// One evaluated option value. The manifest declares each field's type, so a behavior reads the
// field it expects and ignores the rest; a closed token list is a string.
struct ArgValue {
    enum class Kind : std::uint8_t {
        Bool,
        Number,
        String,
        Handler,
    };

    Kind kind = Kind::Bool;
    bool boolean = false;
    double number = 0.0;
    std::string_view text;
    // Keeps `text` alive when the option was a computed string (a temporary). Null for a view over
    // storage the caller owns. A heap string, not an inline one, so `text` stays valid when the
    // args vector reallocates or the value is moved.
    std::shared_ptr<const std::string> owned;
    // A handler arg is an id the generated base resolves to a thunk; a behavior only forwards it to
    // the dispatch that invokes it, so it never calls one itself.
    std::uint32_t handler = 0;
};

// The evaluated options of one update, in manifest order.
struct ArgsView {
    std::span<const ArgValue> values;

    [[nodiscard]] const ArgValue* find(std::string_view name,
                                       std::span<const std::string_view> names) const {
        for (std::size_t index = 0; index < names.size() && index < values.size(); ++index) {
            if (names[index] == name) {
                return &values[index];
            }
        }
        return nullptr;
    }
};

// Builds one evaluated option value from a C++ value.
//
// The IR carries an option's *expression* but not its type, and the generated base evaluates that
// expression to a C++ type the manifest chose. These overloads are therefore where the type
// information lives: codegen writes `make_arg(<expr>)` and the overload picks the kind, so a
// behavior never has to guess and a wrong manifest type is a compile error rather than a silently
// misread option.
[[nodiscard]] inline ArgValue make_arg(bool value) {
    ArgValue arg;
    arg.kind = ArgValue::Kind::Bool;
    arg.boolean = value;
    return arg;
}

[[nodiscard]] inline ArgValue make_arg(double value) {
    ArgValue arg;
    arg.kind = ArgValue::Kind::Number;
    arg.number = value;
    return arg;
}

[[nodiscard]] inline ArgValue make_arg(int value) {
    return make_arg(static_cast<double>(value));
}

[[nodiscard]] inline ArgValue make_arg(std::string_view value) {
    ArgValue arg;
    arg.kind = ArgValue::Kind::String;
    arg.text = value;
    return arg;
}

[[nodiscard]] inline ArgValue make_arg(const std::string& value) {
    return make_arg(std::string_view(value));
}

// A computed string (`cond ? label + " ready" : ""`) is a temporary that would be gone before the
// args are read; the arg takes ownership so its view never dangles.
[[nodiscard]] inline ArgValue make_arg(std::string&& value) {
    ArgValue arg;
    arg.kind = ArgValue::Kind::String;
    arg.owned = std::make_shared<const std::string>(std::move(value));
    arg.text = *arg.owned;
    return arg;
}

[[nodiscard]] inline ArgValue make_arg(const char* value) {
    return make_arg(std::string_view(value));
}

// A callback option: the handler id the generated base resolves to a thunk. A behavior only
// forwards it to the dispatch that invokes it, so it never calls one itself.
[[nodiscard]] inline ArgValue make_handler_arg(std::uint32_t handler) {
    ArgValue arg;
    arg.kind = ArgValue::Kind::Handler;
    arg.handler = handler;
    return arg;
}

// One output value. The manifest declares the type, so the generated base reads the field it
// expects; before the first attach and after detach an output holds its manifest default.
struct OutputValue {
    enum class Kind : std::uint8_t {
        Bool,
        Number,
        String,
        // A record payload (#1188), carried by value so a callback can hand the input event to its
        // handler without allocating. Only a callback payload holds one; no manifest output does.
        KeyEvent,
        PointerEvent,
    };

    Kind kind = Kind::Bool;
    bool boolean = false;
    double number = 0.0;
    std::string_view text;
    KeyEventInfo key_event{};
    PointerEventInfo pointer_event{};
};

// The values a behavior passes to a callback option's handler, in the order the manifest's
// `payload` list declares them (behavior-hooks-v1.md section 4). A fixed array, so reporting a
// payload allocates nothing; `text` views storage the behavior owns and is valid only until the
// next `attach`/`update`/`detach`, so the owner converts it before it returns to the loop.
struct CallbackPayload {
    static constexpr std::size_t kMaxValues = 4;

    std::array<OutputValue, kMaxValues> values{};
    std::size_t count = 0;

    // Appends one value; false when the payload is full (a manifest declares at most kMaxValues).
    bool push_bool(bool value) {
        if (count >= kMaxValues) {
            return false;
        }
        values[count].kind = OutputValue::Kind::Bool;
        values[count].boolean = value;
        ++count;
        return true;
    }
    bool push_number(double value) {
        if (count >= kMaxValues) {
            return false;
        }
        values[count].kind = OutputValue::Kind::Number;
        values[count].number = value;
        ++count;
        return true;
    }
    bool push_string(std::string_view value) {
        if (count >= kMaxValues) {
            return false;
        }
        values[count].kind = OutputValue::Kind::String;
        values[count].text = value;
        ++count;
        return true;
    }
    // A `KeyEvent` / `PointerEvent` record (#1188): copied in, so it outlives the behavior's own
    // storage like a scalar does.
    bool push_key(const KeyEventInfo& value) {
        if (count >= kMaxValues) {
            return false;
        }
        values[count].kind = OutputValue::Kind::KeyEvent;
        values[count].key_event = value;
        ++count;
        return true;
    }
    bool push_pointer(const PointerEventInfo& value) {
        if (count >= kMaxValues) {
            return false;
        }
        values[count].kind = OutputValue::Kind::PointerEvent;
        values[count].pointer_event = value;
        ++count;
        return true;
    }
};

// The engine interface every behavior implements. Instances live in bounded slots counted from the
// IR (as `useEffect` slots do, `component_lifecycle.hpp`), so mounting, updating and unmounting a
// component allocate nothing after the first attach.
class Behavior {
public:
    virtual ~Behavior() = default;

    Behavior(const Behavior&) = delete;
    Behavior& operator=(const Behavior&) = delete;

    // Called when every target ref holds a node. May allocate; may not invoke a callback.
    virtual void attach(const Targets& targets, const Services& services, const ArgsView& args) = 0;
    // Called when the hash of the evaluated value options changed. No allocation; may not invoke a
    // callback.
    virtual void update(const ArgsView& args) = 0;
    // Called once per frame with the current time, for a behavior whose outputs expire (a "Copied"
    // label that clears itself). A behavior with no deadline ignores it. No allocation; may not
    // invoke a callback.
    virtual void tick(double /*now_s*/) {}
    // Called before the target node is destroyed, when a ref becomes empty, and at unmount. Removes
    // every registration. Idempotent.
    virtual void detach() = 0;
    // The current outputs, in manifest order.
    [[nodiscard]] virtual std::span<const OutputValue> outputs() const = 0;
    // The callback-option handler id this behavior bound to the accelerator binding `fired`
    // (`InputDispatchResult::accelerator_fired`), or 0 when it holds no such binding or has no
    // callback for it. The behavior only reports the id; the owner (the generated base or the
    // preview session) resolves it and runs the handler, because a behavior never invokes one.
    [[nodiscard]] virtual std::uint32_t handler_for_binding(std::uint32_t /*fired*/) const {
        return 0;
    }
    // The payload for the callback `handler_for_binding(fired)` named, empty when the callback
    // declares none. The owner reads it right after `handler_for_binding`, passes it to the thunk
    // and drops it: a behavior never invokes a callback itself.
    [[nodiscard]] virtual CallbackPayload payload_for_binding(std::uint32_t /*fired*/) const {
        return {};
    }

protected:
    Behavior() = default;
};

} // namespace tessera::ui::behavior
