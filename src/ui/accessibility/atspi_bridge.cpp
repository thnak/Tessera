// SPDX-License-Identifier: MIT

#include "tessera/ui/accessibility/atspi_bridge.hpp"
#include "tessera/ui/accessibility/live_regions.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <tuple>
#include <utility>

namespace tessera::ui::a11y {
namespace {

constexpr std::string_view kUnknownObject = "org.freedesktop.DBus.Error.UnknownObject";
constexpr std::string_view kUnknownMethod = "org.freedesktop.DBus.Error.UnknownMethod";
constexpr std::string_view kEventInterface = "org.a11y.atspi.Event.Object";
constexpr std::string_view kPeerInterface = "org.freedesktop.DBus.Peer";
constexpr std::string_view kPingMember = "Ping";
constexpr std::string_view kSetMember = "Set";
// How long the first client call waits for the tree the UI thread builds once it is demanded. The
// UI loop ticks accessibility at least every 50 ms even when settled, plus the build itself.
constexpr std::chrono::milliseconds kFirstPublishWait{500};

std::string path_for(A11yIndex index) {
    // `kInvalidIndex` names no node: an announcement belongs to the application, not to a box
    // (accessibility-v1 section 8). Emitting `/org/tessera/accessible/4294967295` for it would be a
    // path no client can resolve, so the root path is the answer - which is also what AT-SPI2 means
    // by an event with no accessible ancestor.
    if (index == kInvalidIndex) {
        return std::string(kAccessiblePathPrefix);
    }
    std::string path(kAccessiblePathPrefix);
    path.append(std::to_string(index));
    return path;
}

} // namespace

AtspiBridge::AtspiBridge(BridgeConfig config)
    : config_(std::move(config)) {
    snapshot_.nodes.reserve(kMaxNodes);
}

void AtspiBridge::publish(const A11ySnapshot& snapshot) {
    std::lock_guard lock(mutex_);
    // A live region whose text changed (or that just appeared, like a toast) speaks: diff against
    // the snapshot being replaced before it is overwritten. Publishing happens on dirty changes, so
    // the temporary queue is not a frame cost.
    {
        accessibility::AnnouncementQueue spoken;
        if (collect_live_announcements(snapshot_, snapshot, spoken) > 0) {
            (void)post_announcements(spoken);
        }
    }
    post_tree_events(snapshot);
    // A plain copy keeps the bridge thread free of scene/shared_ptr lifetime rules; the builder
    // already bounds the snapshot at kMaxNodes, and publishing happens on dirty changes, not
    // frames.
    snapshot_.nodes.assign(snapshot.nodes.begin(), snapshot.nodes.end());
    // The selection travels with the tree (issue #1326 tail T3b): a client must never read a
    // caret or range against a tree it was not captured from.
    snapshot_.selection = snapshot.selection;
    {
        std::lock_guard demand_lock(demand_mutex_);
        published_.store(true, std::memory_order_release);
    }
    demand_cv_.notify_all();
}

void AtspiBridge::note_demand(const ParsedMessage& call) {
    // Peer and Introspectable are how a bus or a tool probes a name, not a client reading the tree.
    // Neither is the registry writing `Application.Id` while it embeds us.
    const std::string_view iface = call.header.interface;
    if (iface == kPeerInterface || iface == "org.freedesktop.DBus.Introspectable" ||
        (iface == kPropertiesInterface && call.header.member == kSetMember)) {
        return;
    }
    if (parse_object_path(call.header.path) == kInvalidIndex) {
        return;
    }
    if (demanded_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    wake_ui();
    std::unique_lock lock(demand_mutex_);
    demand_cv_.wait_for(lock, kFirstPublishWait,
                        [this] { return published_.load(std::memory_order_acquire); });
}

bool AtspiBridge::post_event(const A11yEvent& event) {
    const bool queued = events_.push(event);
    if (queued) {
        std::lock_guard lock(wake_mutex_);
        if (event_wake_) {
            event_wake_();
        }
    }
    return queued;
}

void AtspiBridge::set_event_wake(std::function<void()> wake) {
    std::lock_guard lock(wake_mutex_);
    event_wake_ = std::move(wake);
}

void AtspiBridge::set_ui_wake(std::function<void()> wake) {
    std::lock_guard lock(wake_mutex_);
    ui_wake_ = std::move(wake);
}

void AtspiBridge::wake_ui() {
    std::lock_guard lock(wake_mutex_);
    if (ui_wake_) {
        ui_wake_();
    }
}

std::size_t AtspiBridge::post_announcements(accessibility::AnnouncementQueue& announcements) {
    // Drained without the bridge mutex: `AnnouncementQueue` has its own, and taking both here would
    // order them for no benefit - the bridge thread never touches the announcement queue.
    std::size_t posted = 0;
    accessibility::Announcement announcement;
    while (announcements.take_next(announcement)) {
        if (announcement.text.empty()) {
            continue; // an empty message is not something to speak
        }
        // `Off` never reaches the queue (the announcer refuses it), but a queue written by a future
        // caller could carry one; skipping it here keeps `post_event` from emitting a signal whose
        // priority would be meaningless.
        if (announcement.channel == accessibility::LiveChannel::Off) {
            continue;
        }
        const bool assertive = announcement.channel == accessibility::LiveChannel::Assertive;
        if (post_event(make_announcement_event(announcement.text, assertive))) {
            ++posted;
        }
    }
    return posted;
}

std::size_t AtspiBridge::take_actions(std::span<ActionRequest> out) {
    std::lock_guard lock(mutex_);
    const std::size_t taken = std::min(out.size(), action_count_);
    for (std::size_t index = 0; index < taken; ++index) {
        out[index] = actions_[(action_head_ + index) % kMaxPendingActions];
    }
    action_head_ = (action_head_ + taken) % kMaxPendingActions;
    action_count_ -= taken;
    return taken;
}

std::expected<void, WireError> AtspiBridge::dispatch(std::span<const std::uint8_t> message,
                                                     std::vector<std::uint8_t>& out) {
    const auto parsed = parse_message(message);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    // Replies and signals on this connection are not ours to answer; the bridge only serves calls.
    if (parsed->header.type != MessageType::MethodCall) {
        return {};
    }
    if (demand_driven_.load(std::memory_order_acquire) &&
        !demanded_.load(std::memory_order_acquire)) {
        note_demand(*parsed);
    }
    std::lock_guard lock(mutex_);
    failed_reply_error_ = WireError::None;
    handle_call(*parsed, out);
    if (failed_reply_error_ != WireError::None) {
        // The handler answered but the wire could not carry it (`finish_reply` counted the loss):
        // surface it as this call's failure so the session tears the connection down instead of
        // leaving the client waiting on a reply that will never arrive.
        return std::unexpected(failed_reply_error_);
    }
    return {};
}

void AtspiBridge::handle_call(const ParsedMessage& call, std::vector<std::uint8_t>& out) {
    // `Peer` holds for every path: the registry pings `/` and drops an application that refuses.
    if (call.header.interface == kPeerInterface && call.header.member == kPingMember) {
        start_reply(call.header, std::string_view{});
        std::ignore = finish_reply(out);
        return;
    }
    const A11yIndex index = parse_object_path(call.header.path);
    if (index == kInvalidIndex || static_cast<std::size_t>(index) >= snapshot_.nodes.size()) {
        start_error(call.header, kUnknownObject, "no such accessible");
        // A failed finish already counted the loss and retained the error for `dispatch`; the
        // UnknownObject error cannot be sent by another channel, so nothing more can be done here.
        std::ignore = finish_reply(out);
        return;
    }
    const std::string_view iface = call.header.interface;
    bool handled = false;
    if (iface.empty() || iface == kAccessibleInterface) {
        handled = handle_accessible(call, index, out);
    } else if (iface == kApplicationInterface) {
        handled = handle_application(call, out);
    } else if (iface == kActionInterface) {
        handled = handle_action(call, index, out);
    } else if (iface == kComponentInterface) {
        handled = handle_component(call, index, out);
    } else if (iface == kTextInterface) {
        handled = handle_text(call, index, out);
    } else if (iface == kValueInterface) {
        handled = handle_value(call, index, out);
    } else if (iface == kTableInterface) {
        handled = handle_table(call, index, out);
    } else if (iface == kTableCellInterface) {
        handled = handle_table_cell(call, index, out);
    } else if (iface == kPropertiesInterface) {
        handled = handle_properties(call, index, out);
    }
    if (!handled) {
        start_error(call.header, kUnknownMethod, "unsupported method");
        std::ignore = finish_reply(out);
    }
    // Handled calls already finished (and, on failure, counted) their reply inside the handler;
    // `dispatch` turns a retained failure into its own error return.
}

std::size_t AtspiBridge::emit_events(std::vector<std::uint8_t>& out, std::size_t max_events) {
    std::lock_guard lock(mutex_);
    std::array<A11yEvent, kMaxEventBatch> batch{};
    const std::size_t limit = std::min({max_events, batch.size(), kMaxEventBatch});
    const std::size_t taken = events_.take(std::span<A11yEvent>(batch.data(), limit));
    for (std::size_t index = 0; index < taken; ++index) {
        write_event_signal(batch[index], out);
    }
    return taken;
}

void AtspiBridge::set_bus_name(std::string name) {
    std::lock_guard lock(mutex_);
    bus_name_ = std::move(name);
}

std::string_view AtspiBridge::bus_name() const {
    std::lock_guard lock(mutex_);
    return bus_name_;
}

void AtspiBridge::set_bus_address(std::string address) {
    std::lock_guard lock(mutex_);
    config_.bus_address = std::move(address);
}

void AtspiBridge::set_desktop(std::string_view name, std::string_view path) {
    std::lock_guard lock(mutex_);
    desktop_name_.assign(name);
    desktop_path_.assign(path);
}

std::uint32_t AtspiBridge::next_serial() {
    const std::uint32_t serial = serial_.fetch_add(1, std::memory_order_relaxed);
    // D-Bus reserves serial 0; skipping it keeps a long-lived bridge valid even after a wrap.
    if (serial == 0) {
        return serial_.fetch_add(1, std::memory_order_relaxed);
    }
    return serial;
}

std::size_t AtspiBridge::node_count() const {
    std::lock_guard lock(mutex_);
    return snapshot_.nodes.size();
}

std::size_t AtspiBridge::pending_events() const {
    return events_.size();
}

std::size_t AtspiBridge::coalesced_events() const {
    return events_.coalesced();
}

std::size_t AtspiBridge::dropped_events() const {
    return events_.dropped();
}

std::size_t AtspiBridge::failed_replies() const {
    std::lock_guard lock(mutex_);
    return failed_replies_;
}

MessageWriter& AtspiBridge::start_reply(const MessageHeader& call, std::string_view signature) {
    writer_.reset();
    MessageHeader header;
    header.type = MessageType::MethodReturn;
    header.serial = next_serial();
    header.reply_serial = call.serial;
    header.destination = call.sender;
    header.signature = std::string(signature);
    std::ignore = writer_.begin_message(header);
    return writer_;
}

void AtspiBridge::start_error(const MessageHeader& call, std::string_view name,
                              std::string_view text) {
    writer_.reset();
    MessageHeader header;
    header.type = MessageType::Error;
    header.serial = next_serial();
    header.reply_serial = call.serial;
    header.destination = call.sender;
    header.error_name = std::string(name);
    header.signature = "s";
    std::ignore = writer_.begin_message(header);
    writer_.write_string(text);
}

std::expected<void, WireError> AtspiBridge::finish_reply(std::vector<std::uint8_t>& out) {
    const auto finished = writer_.end_message();
    if (!finished) {
        // The reply is lost: count it and retain the cause for `dispatch`, which returns it after
        // the handler so the failure is reported instead of silently dropping the caller's reply.
        ++failed_replies_;
        failed_reply_error_ = finished.error();
        return finished;
    }
    const auto bytes = writer_.bytes();
    out.insert(out.end(), bytes.begin(), bytes.end());
    return {};
}

void AtspiBridge::write_reference(MessageWriter& writer, A11yIndex index) {
    writer.begin_struct();
    if (index == kInvalidIndex) {
        // An empty bus name is AT-SPI2's null reference; the path is a stable, meaningless
        // placeholder.
        writer.write_string("");
        writer.write_object_path(kNullObjectPath);
    } else {
        writer.write_string(bus_name_);
        writer.write_object_path(path_for(index));
    }
    writer.end_struct();
}

void AtspiBridge::write_parent_reference(MessageWriter& writer, A11yIndex index) {
    if (index != 0 || desktop_path_.empty()) {
        write_reference(writer, parent_of(index));
        return;
    }
    writer.begin_struct();
    writer.write_string(desktop_name_);
    writer.write_object_path(desktop_path_);
    writer.end_struct();
}

std::string_view AtspiBridge::accessible_name(A11yIndex index) const {
    const std::string_view name = name_of(snapshot_.nodes[index]);
    return name.empty() && index == 0 ? std::string_view(config_.application_name) : name;
}

AtspiRole AtspiBridge::root_role(A11yIndex index) const {
    const Role role = snapshot_.nodes[index].role;
    return index == 0 && role == Role::Generic ? AtspiRole::Application : atspi_role(role);
}

A11yIndex AtspiBridge::parent_of(A11yIndex index) const {
    for (std::size_t candidate = 0; candidate < snapshot_.nodes.size(); ++candidate) {
        const A11yNode& node = snapshot_.nodes[candidate];
        for (std::uint16_t child = 0; child < node.child_count; ++child) {
            if (node.children()[child] == index) {
                return static_cast<A11yIndex>(candidate);
            }
        }
    }
    return kInvalidIndex;
}

bool AtspiBridge::queue_action(const ActionRequest& request) {
    // Identical (node, action, selection kind) requests coalesce: a screen reader that clicks
    // twice before the next tick gets one command, never a burst. A caret move updates the queued
    // offsets in place, so a client that moves the caret repeatedly before a tick moves it once.
    for (std::size_t offset = 0; offset < action_count_; ++offset) {
        ActionRequest& queued = actions_[(action_head_ + offset) % kMaxPendingActions];
        if (queued.node == request.node && queued.action == request.action &&
            queued.selection == request.selection) {
            queued.value = request.value;
            queued.action_index = request.action_index;
            queued.selection_start = request.selection_start;
            queued.selection_end = request.selection_end;
            return true;
        }
    }
    if (action_count_ >= kMaxPendingActions) {
        return false;
    }
    actions_[(action_head_ + action_count_) % kMaxPendingActions] = request;
    ++action_count_;
    wake_ui();
    return true;
}

void AtspiBridge::write_event_signal(const A11yEvent& event, std::vector<std::uint8_t>& out) {
    // An announcement has no node on purpose (accessibility-v1 section 8): it is the one event that
    // outlives the component that produced it, so it must not be dropped by the node check that
    // guards every other kind. It is addressed to the application's own path instead.
    const bool announcement = event.kind == EventKind::Announcement;
    if (!announcement && (event.node == kInvalidIndex ||
                          static_cast<std::size_t>(event.node) >= snapshot_.nodes.size())) {
        return;
    }
    writer_.reset();
    MessageHeader header;
    header.type = MessageType::Signal;
    header.serial = next_serial();
    header.path = path_for(event.node);
    header.interface = std::string(kEventInterface);
    header.member = std::string(event_signal_member(event.kind));
    header.signature = "siiva{sv}";
    if (!writer_.begin_message(header)) {
        return;
    }
    const std::string detail(event_detail(event));
    writer_.write_string(detail);
    writer_.write_int32(event.detail1);
    writer_.write_int32(event.detail2);
    if (event.kind == EventKind::BoundsChanged) {
        // `any_data` of a bounds change is the new rectangle, as at-spi2-atk sends it.
        const auto& bounds = snapshot_.nodes[event.node].bounds;
        writer_.write_variant("(iiii)", [&bounds](MessageWriter& value) {
            value.write_struct([&bounds](MessageWriter& rect) {
                rect.write_int32(static_cast<std::int32_t>(std::lround(bounds.x)));
                rect.write_int32(static_cast<std::int32_t>(std::lround(bounds.y)));
                rect.write_int32(static_cast<std::int32_t>(std::lround(bounds.width)));
                rect.write_int32(static_cast<std::int32_t>(std::lround(bounds.height)));
            });
        });
    } else {
        writer_.write_variant(
            "s", [&event](MessageWriter& value) { value.write_string(event_value(event)); });
    }
    writer_.write_array('{', [](MessageWriter&) {});
    if (!writer_.end_message()) {
        return;
    }
    const auto bytes = writer_.bytes();
    out.insert(out.end(), bytes.begin(), bytes.end());
}

} // namespace tessera::ui::a11y
