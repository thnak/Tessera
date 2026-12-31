// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/dbus/wire.hpp"
#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/accessibility/announcement_queue.hpp"
#include "tessera/ui/accessibility/atspi_events.hpp"
#include "tessera/ui/accessibility/atspi_mapping.hpp"
#include "tessera/ui/accessibility/text_selection.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::a11y {

// The D-Bus wire codec lives in the bottom-level `tessera_dbus` target (src/dbus) so the HAL's
// Linux appearance watcher can share it without the HAL depending on this UI-layer library. The
// bridge's own surface is written in terms of these types, so they are re-exported here: a caller
// that dispatches a message through `AtspiBridge` needs the codec's errors/reader/writer anyway,
// and one spelling keeps this header's contract stable for the bridge's tests.
using tessera::dbus::kMaxWireBody;
using tessera::dbus::kMaxWireFieldBytes;
using tessera::dbus::kMaxWireMessage;
using tessera::dbus::MessageHeader;
using tessera::dbus::MessageReader;
using tessera::dbus::MessageType;
using tessera::dbus::MessageWriter;
using tessera::dbus::parse_message;
using tessera::dbus::ParsedMessage;
using tessera::dbus::WireError;

// AT-SPI2 bridge core (docs/specs/accessibility-v1.md section 7, docs/design/accessibility.md
// section 3). It turns the immutable semantics snapshot into the six interfaces an assistive
// technology calls - Accessible, Application, Action, Component, Text, Value - and turns queued
// semantic events into `org.a11y.atspi.Event.Object` signals.
//
// Threading (ADR-021): the UI thread only calls `publish` (a bounded snapshot copy) and
// `post_event` (a bounded queue push); both take a mutex for a few microseconds and never touch
// I/O. `dispatch`/`emit_events` run on the bridge thread, where the caller also pumps the
// transport. Actions never run here: `DoAction`/`GrabFocus`/`SetCurrentValue` validate and append
// an `ActionRequest`, and the UI thread drains them at a tick boundary (`take_actions`).
struct ActionRequest {
    A11yIndex node = kInvalidIndex;
    Action action = Action::None;
    std::uint32_t action_index = 0;
    double value = 0.0; // SetValue payload (unused for the other actions)
    // A caret/selection request from the Text interface (issue #1326 tail T3b). `None` means the
    // request is an ordinary `action`; otherwise the UI thread installs `[selection_start,
    // selection_end)` (UTF-8 byte offsets, already converted from the client's code points) in
    // `node`'s static text, with `Caret` carrying a collapsed range (start == end).
    TextSelectionRequest selection = TextSelectionRequest::None;
    std::uint32_t selection_start = 0;
    std::uint32_t selection_end = 0;
};

inline constexpr std::size_t kMaxPendingActions = 32;
// Largest event batch one `emit_events` call may serialize, keeping a single pump iteration
// bounded.
inline constexpr std::size_t kMaxEventBatch = 8;

struct BridgeConfig {
    std::string application_name = "Tessera";
    std::string application_version = "0.1";
    std::string toolkit_name = "Tessera";
    std::string locale = "en";
    // The accessibility bus address reported by `GetApplicationBusAddress`; the caller fills it in
    // once the registry has answered.
    std::string bus_address;
};

// Object path of snapshot index 0 comes from `kRootObjectPath` (atspi_mapping.hpp): the root
// object also carries the Application interface.

class AtspiBridge {
public:
    explicit AtspiBridge(BridgeConfig config = {});

    // UI thread: publish the latest snapshot. The copy is bounded by kMaxNodes and does not
    // allocate per node beyond one vector. Against the tree it replaces, it queues the focus,
    // state, name, value and bounds events (atspi_publish_events.cpp).
    void publish(const A11ySnapshot& snapshot);
    // UI thread: queue a semantic event (bounded, coalescing).
    [[nodiscard]] bool post_event(const A11yEvent& event);
    // Called on the posting thread after an event was queued, so the bridge thread can leave a long
    // idle wait and send it. `AtspiSession` installs it; an empty function removes it. The callback
    // must be cheap and must not call back into the bridge.
    void set_event_wake(std::function<void()> wake);
    // Wakes the UI thread, which may be parked with nothing to draw: called when a client first
    // asks for the tree, when an action is queued and when the session ends. It must be safe on
    // any thread (`hal::Platform::wake`). Install before the session starts.
    void set_ui_wake(std::function<void()> wake);
    void wake_ui();

    // Demand-driven tree (a screen reader that is not running costs nothing). Off by default: the
    // tree is then wanted from the start, as every caller before this existed. With it on,
    // `demanded()` is false until the first method call from a client reaches one of this
    // bridge's objects, and the UI thread builds and publishes no tree before that. The first such
    // call waits on the bridge thread (never the UI thread) for the first publish, up to
    // `kFirstPublishWait`, so the client sees the tree and not an empty application. The latch
    // never resets: a client that has once asked is assumed to keep listening.
    void set_demand_driven(bool on) noexcept {
        demand_driven_.store(on, std::memory_order_release);
    }
    // UI thread: the retained tree is out of date and nobody has asked for a new one yet. The
    // first client call then waits for the next publish, and falls back to the retained tree.
    void mark_stale() noexcept {
        published_.store(false, std::memory_order_release);
    }
    [[nodiscard]] bool demanded() const noexcept {
        return !demand_driven_.load(std::memory_order_acquire) ||
               demanded_.load(std::memory_order_acquire);
    }

    // Drains every queued live-region announcement into the event queue (accessibility-v1 section
    // 8). Call it on the UI thread after the tick that could have produced one, and before the
    // bridge thread's next `emit_events`.
    //
    // **Why one direction.** An announcement is the only accessibility fact with no node behind it,
    // so it cannot arrive through `publish`. Draining here keeps the queue the producer's and the
    // event queue the bridge's, which is the split `post_event` already documents.
    //
    // Returns how many were posted, so a caller can skip its own bookkeeping when nothing spoke.
    std::size_t post_announcements(accessibility::AnnouncementQueue& announcements);
    // UI thread: drain action requests that arrived from assistive technology.
    [[nodiscard]] std::size_t take_actions(std::span<ActionRequest> out);

    // Bridge thread: answer one incoming message. Replies are appended to `out`; messages that are
    // not method calls (replies, signals) are ignored. A framing failure is returned, not thrown.
    [[nodiscard]] std::expected<void, WireError> dispatch(std::span<const std::uint8_t> message,
                                                          std::vector<std::uint8_t>& out);
    // Bridge thread: serialize up to `max_events` queued events as D-Bus signals.
    [[nodiscard]] std::size_t emit_events(std::vector<std::uint8_t>& out,
                                          std::size_t max_events = kMaxEventBatch);

    void set_bus_name(std::string name);
    [[nodiscard]] std::string_view bus_name() const;
    // The desktop reference `Socket.Embed` returned: the application root's parent.
    void set_desktop(std::string_view name, std::string_view path);
    // The accessibility bus address the registry returned, reported by
    // `GetApplicationBusAddress`. `AtspiSession` fills it in after `org.a11y.Bus.GetAddress`.
    void set_bus_address(std::string address);
    [[nodiscard]] const BridgeConfig& config() const {
        return config_;
    }
    [[nodiscard]] std::uint32_t next_serial();

    [[nodiscard]] std::size_t node_count() const;
    [[nodiscard]] std::size_t pending_events() const;
    [[nodiscard]] std::size_t coalesced_events() const;
    [[nodiscard]] std::size_t dropped_events() const;
    // Replies whose wire encoding failed at `finish_reply` and so never reached `out`: the client
    // sees silence for that call instead of a return or error. Counted (like `dropped_events`)
    // because the bridge thread has no caller to throw to and the session above it cannot tell a
    // lost reply from a slow one; a nonzero count means replies are being lost.
    [[nodiscard]] std::size_t failed_replies() const;

private:
    void handle_call(const ParsedMessage& call, std::vector<std::uint8_t>& out);
    bool handle_accessible(const ParsedMessage& call, A11yIndex index,
                           std::vector<std::uint8_t>& out);
    bool handle_application(const ParsedMessage& call, std::vector<std::uint8_t>& out);
    bool handle_action(const ParsedMessage& call, A11yIndex index, std::vector<std::uint8_t>& out);
    bool handle_component(const ParsedMessage& call, A11yIndex index,
                          std::vector<std::uint8_t>& out);
    bool handle_text(const ParsedMessage& call, A11yIndex index, std::vector<std::uint8_t>& out);
    bool handle_value(const ParsedMessage& call, A11yIndex index, std::vector<std::uint8_t>& out);
    // `org.a11y.atspi.Table` and `TableCell` (see atspi_table.cpp).
    bool handle_table(const ParsedMessage& call, A11yIndex index, std::vector<std::uint8_t>& out);
    bool handle_table_cell(const ParsedMessage& call, A11yIndex index,
                           std::vector<std::uint8_t>& out);
    bool write_table_property(MessageWriter& writer, A11yIndex index, std::string_view interface,
                              std::string_view property);
    // `org.freedesktop.DBus.Properties` `Get`/`GetAll` (see atspi_properties.cpp).
    bool handle_properties(const ParsedMessage& call, A11yIndex index,
                           std::vector<std::uint8_t>& out);
    // `Properties.Set`: `Application.Id` (the registry sets it) and `Value.CurrentValue`.
    bool handle_property_set(const ParsedMessage& call, A11yIndex index,
                             std::vector<std::uint8_t>& out);
    // Writes the variant value for one interface property; false when the interface or the property
    // is not part of the bridge's property table.
    bool write_property_value(MessageWriter& writer, A11yIndex index, std::string_view interface,
                              std::string_view property);

    MessageWriter& start_reply(const MessageHeader& call, std::string_view signature);
    void start_error(const MessageHeader& call, std::string_view name, std::string_view text);
    // Ends the reply `start_reply`/`start_error` began and appends it to `out`. On failure the
    // reply is lost (nothing is appended), `failed_reply_error_` keeps the `WireError`, and
    // `failed_replies_` counts it; the caller still reports the call handled, because the call
    // *was* answered - the wire just could not carry the answer. `dispatch` returns the retained
    // error after the handler, so the session sees a protocol failure instead of silence.
    [[nodiscard]] std::expected<void, WireError> finish_reply(std::vector<std::uint8_t>& out);
    // Replies InvalidArgs and reports the method as handled.
    bool reply_invalid_args(const MessageHeader& call, std::span<const std::uint8_t> body,
                            std::vector<std::uint8_t>& out);

    // Appends a `(so)` accessible reference for `index`; kInvalidIndex writes the null reference.
    void write_reference(MessageWriter& writer, A11yIndex index);
    // The parent reference of `index`: the desktop for the application root.
    void write_parent_reference(MessageWriter& writer, A11yIndex index);
    // `name_of`, except that an unnamed application root is named after the application.
    [[nodiscard]] std::string_view accessible_name(A11yIndex index) const;
    // `atspi_role`, except that a plain root is the application object itself.
    [[nodiscard]] AtspiRole root_role(A11yIndex index) const;
    // Queues the events that `next` implies over the retained tree. Caller holds `mutex_`.
    void post_tree_events(const A11ySnapshot& next);
    [[nodiscard]] A11yIndex parent_of(A11yIndex index) const;
    [[nodiscard]] bool queue_action(const ActionRequest& request);
    void write_event_signal(const A11yEvent& event, std::vector<std::uint8_t>& out);

    // Latches `demanded_` on a call to one of this bridge's objects and waits for the first
    // publish.
    void note_demand(const ParsedMessage& call);

    std::atomic<bool> demand_driven_{false};
    std::atomic<bool> demanded_{false};
    std::atomic<bool> published_{false};
    std::mutex demand_mutex_;
    std::condition_variable demand_cv_;
    std::mutex wake_mutex_;
    std::function<void()> event_wake_;
    std::function<void()> ui_wake_;
    mutable std::mutex mutex_;
    A11ySnapshot snapshot_;
    BridgeConfig config_;
    EventQueue events_;
    std::array<ActionRequest, kMaxPendingActions> actions_{};
    std::size_t action_head_ = 0;
    std::size_t action_count_ = 0;
    std::string bus_name_;
    std::string desktop_name_;
    std::string desktop_path_;
    std::int32_t application_id_ = 0;
    // (node id, previous index) of the retained tree, sorted; reused between publishes.
    std::vector<std::pair<NodeId, A11yIndex>> previous_ids_;
    std::string path_buffer_;
    std::atomic<std::uint32_t> serial_{1};
    MessageWriter writer_;
    // The last `finish_reply` failure, retained so `dispatch` can return it after the handler
    // reports the call handled. Written and read only under `mutex_` (dispatch holds it, and
    // `failed_replies()` takes it), so no atomic is needed.
    WireError failed_reply_error_ = WireError::None;
    std::size_t failed_replies_ = 0;
};

} // namespace tessera::ui::a11y
