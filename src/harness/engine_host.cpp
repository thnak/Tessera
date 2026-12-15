// SPDX-License-Identifier: MIT

#include "tessera/automation/engine_host.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::automation {
namespace {

namespace harness = tessera::harness;
namespace ui = tessera::ui;
namespace virt = tessera::ui::virtualization;

// One event per fixed simulation step, so timestamps never depend on a wall clock.
constexpr double kEventStepSeconds = 1.0 / 60.0;

ui::virtualization::ScrollAlignment
to_engine_alignment(harness::ScrollIntoViewAlignment alignment) {
    switch (alignment) {
    case harness::ScrollIntoViewAlignment::Start:
        return virt::ScrollAlignment::Start;
    case harness::ScrollIntoViewAlignment::Center:
        return virt::ScrollAlignment::Center;
    case harness::ScrollIntoViewAlignment::End:
        return virt::ScrollAlignment::End;
    case harness::ScrollIntoViewAlignment::Nearest:
        return virt::ScrollAlignment::Nearest;
    }
    return virt::ScrollAlignment::Nearest;
}

harness::ProtocolError error(harness::ProtocolErrorCode code, std::string message,
                             std::string detail = {}) {
    return harness::ProtocolError{code, std::move(message), std::move(detail), std::nullopt};
}

std::unexpected<harness::ProtocolError> unexpected(harness::ProtocolError value) {
    return std::unexpected(std::move(value));
}

// Depth-capped like the snapshot and accessibility walks (security review finding S14). A manifest
// bounds the node *count* (`kMaxManifestNodes`) but not the tree *depth*, so a single long parent
// chain reaches this recursion before any snapshot runs. Stopping at the snapshot depth returns
// nullptr, which surfaces the existing `UiIdNotFound` error instead of exhausting the stack.
ui::Node* find_visible(ui::Node& node, harness::UiId ui_id, std::size_t depth = 0) {
    if (depth > ui::automation::kMaxSnapshotDepth) {
        return nullptr;
    }
    if (!node.rendered() || node.presence_exiting()) {
        return nullptr;
    }
    if (node.automation_id() == ui_id) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_visible(*child, ui_id, depth + 1); found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

ui::InputEvent pointer_event(ui::InputEventType type, const ui::rhi::Rect& bounds,
                             double timestamp) {
    ui::InputEvent event;
    event.type = type;
    event.timestamp_s = timestamp;
    event.x = bounds.x + bounds.width * 0.5f;
    event.y = bounds.y + bounds.height * 0.5f;
    event.pointer_id = 0;
    event.pointer_kind = ui::PointerKind::Mouse;
    event.button = ui::PointerButton::Left;
    event.is_primary = true;
    return event;
}

// Largest prefix of `text` that fits `max_bytes` and ends on a UTF-8 sequence boundary. The script
// parser already guarantees valid UTF-8; this only splits it for the 256-byte inline event payload.
std::size_t chunk_length(std::string_view text, std::size_t offset, std::size_t max_bytes) {
    std::size_t length = std::min(max_bytes, text.size() - offset);
    while (length > 0 && offset + length < text.size() &&
           (static_cast<unsigned char>(text[offset + length]) & 0xC0U) == 0x80U) {
        --length;
    }
    return length;
}

bool finite_bounds(const ui::rhi::Rect& bounds) {
    return std::isfinite(bounds.x) && std::isfinite(bounds.y) && std::isfinite(bounds.width) &&
           std::isfinite(bounds.height);
}

} // namespace

EngineAutomationHost::EngineAutomationHost(ui::Node& root, app::AppHost& host,
                                           runtime::RuntimeLoop& loop, Config config)
    : root_(root),
      host_(host),
      loop_(loop),
      config_(config) {
    if (config_.max_snapshot_nodes == 0) {
        config_.max_snapshot_nodes = kMaxSnapshotNodes;
    }
}

EngineAutomationHost::EngineAutomationHost(ui::Node& root, app::AppHost& host,
                                           runtime::RuntimeLoop& loop)
    : EngineAutomationHost(root, host, loop, Config{}) {}

void EngineAutomationHost::set_diagnostics(AutomationDiagnostics diagnostics) {
    config_.diagnostics = diagnostics;
}

const AutomationDiagnostics& EngineAutomationHost::diagnostics() const noexcept {
    return config_.diagnostics;
}

void EngineAutomationHost::record(std::string_view name,
                                  diagnostics::TraceCategory category) const {
    if (!diagnostics_enabled() || config_.diagnostics.trace == nullptr) {
        return;
    }
    config_.diagnostics.trace->instant(name, category);
    ++stats_.trace_events;
}

double EngineAutomationHost::next_event_seconds() {
    const double timestamp = static_cast<double>(event_count_) * kEventStepSeconds;
    ++event_count_;
    return timestamp;
}

ui::Node* EngineAutomationHost::find_target(harness::UiId ui_id) const {
    if (ui_id == 0) {
        return nullptr; // 0 means "no automation id"; it is never a target
    }
    return find_visible(root_, ui_id);
}

void EngineAutomationHost::settle() {
    if (!host_.frame_due()) {
        return;
    }
    // One settle frame, zero dt: state changed by input reaches style/layout/paint exactly once,
    // and the caller's next tick sees a clean tree.
    (void)host_.begin_frame(0.0);
    host_.end_frame();
    ++stats_.settle_frames;
}

std::expected<void, harness::ProtocolError>
EngineAutomationHost::dispatch_action(const harness::ActionCommand& action) {
    ++stats_.actions;
    // An indexed scrollIntoView addresses a virtual collection, not a realized node: resolve the
    // collection container by uiId and let the collection realize the item. Every other action (and
    // scrollIntoView without an index) keeps the node-targeting path below.
    if (action.kind == harness::ActionKind::ScrollIntoView && action.item_index.has_value()) {
        ui::Node* target = find_target(action.ui_id);
        if (target == nullptr) {
            return unexpected(error(harness::ProtocolErrorCode::UiIdNotFound,
                                    "no visible node matches the automation id",
                                    std::to_string(action.ui_id)));
        }
        VirtualCollection* collection = config_.virtual_collections == nullptr
                                            ? nullptr
                                            : config_.virtual_collections->find(*target);
        if (collection == nullptr) {
            return unexpected(error(harness::ProtocolErrorCode::UiIdNotFound,
                                    "no virtual collection matches the automation id",
                                    std::to_string(action.ui_id)));
        }
        return scroll_into_view_item(*collection, *action.item_index, action.alignment);
    }
    const auto resolved = resolve_target(action.ui_id, action.item_key);
    if (!resolved.has_value()) {
        return std::unexpected(resolved.error());
    }
    ui::Node* target = *resolved;
    switch (action.kind) {
    case harness::ActionKind::Click:
        return click(*target);
    case harness::ActionKind::SetValue:
        return type_text(*target, action.value);
    case harness::ActionKind::Focus:
        return focus(*target);
    case harness::ActionKind::Scroll:
        return scroll(*target, action.scroll_dx, action.scroll_dy);
    case harness::ActionKind::ScrollIntoView:
        return scroll_into_view(*target);
    }
    return unexpected(error(harness::ProtocolErrorCode::InvalidArgument, "unknown action kind"));
}

void EngineAutomationHost::refresh_virtual_collections() {
    if (config_.virtual_collections != nullptr) {
        config_.virtual_collections->refresh_all();
    }
}

std::expected<void, harness::ProtocolError>
EngineAutomationHost::scroll_into_view_item(VirtualCollection& collection, std::size_t index,
                                            harness::ScrollIntoViewAlignment alignment) {
    const std::size_t count = collection.item_count();
    if (index >= count) {
        return unexpected(error(harness::ProtocolErrorCode::InvalidArgument,
                                "itemIndex " + std::to_string(index) +
                                    " is outside the collection's " + std::to_string(count) +
                                    " items",
                                std::to_string(index) + "/" + std::to_string(count)));
    }
    const auto outcome = collection.scroll_to_index(index, to_engine_alignment(alignment));
    if (!outcome.has_value()) {
        return unexpected(error(harness::ProtocolErrorCode::Internal,
                                "virtual collection could not realize the item",
                                std::to_string(index)));
    }
    // Realization adds/removes item children, which dirties layout; one settle frame applies it.
    // The collection then re-places the window because layout assigned flow bounds to the items.
    settle();
    refresh_virtual_collections();
    record("automation.scrollIntoView", diagnostics::TraceCategory::Input);
    return {};
}

std::expected<void, harness::ProtocolError> EngineAutomationHost::click(ui::Node& target) {
    const auto bounds = target.world_bounds();
    if (!finite_bounds(bounds)) {
        return unexpected(error(harness::ProtocolErrorCode::Internal,
                                "click target has non-finite bounds", "bounds"));
    }
    const ui::InputEvent move =
        pointer_event(ui::InputEventType::PointerMove, bounds, next_event_seconds());
    const ui::InputEvent down =
        pointer_event(ui::InputEventType::PointerDown, bounds, next_event_seconds());
    const ui::InputEvent up =
        pointer_event(ui::InputEventType::PointerUp, bounds, next_event_seconds());
    // The whole gesture goes through the pump's bounded queue, exactly like platform input: hover,
    // implicit capture, focus and click synthesis are the production code paths.
    if (!pump_.queue().push(move) || !pump_.queue().push(down) || !pump_.queue().push(up)) {
        return unexpected(
            error(harness::ProtocolErrorCode::Internal, "input queue is full", "click"));
    }
    (void)pump_.pump(root_, loop_);
    settle();
    record("automation.click", diagnostics::TraceCategory::Input);
    return {};
}

std::expected<void, harness::ProtocolError>
EngineAutomationHost::type_text(ui::Node& target, const std::string& text) {
    if (!target.focusable()) {
        return unexpected(error(harness::ProtocolErrorCode::InvalidArgument,
                                "type target is not focusable",
                                std::to_string(target.automation_id())));
    }
    // Programmatic focus uses the same FocusManager the input router drives; the committed text
    // then reaches the focused node as EditText through the pump.
    if (!pump_.router().focus_manager().request_focus(&target)) {
        return unexpected(error(harness::ProtocolErrorCode::InvalidArgument,
                                "type target cannot take focus",
                                std::to_string(target.automation_id())));
    }
    std::size_t offset = 0;
    while (offset < text.size()) {
        const std::size_t length = chunk_length(text, offset, ui::kMaxEditTextBytes);
        if (length == 0) {
            return unexpected(error(harness::ProtocolErrorCode::Internal,
                                    "typed text is not valid UTF-8", "text"));
        }
        ui::InputEvent event;
        event.type = ui::InputEventType::EditText;
        event.timestamp_s = next_event_seconds();
        std::copy_n(text.data() + offset, length, event.text.begin());
        event.text_size = static_cast<std::uint32_t>(length);
        event.text_truncated = offset + length < text.size();
        if (!pump_.queue().push(event)) {
            return unexpected(
                error(harness::ProtocolErrorCode::Internal, "input queue is full", "type"));
        }
        offset += length;
        if (pump_.queue().size() == pump_.queue().capacity()) {
            (void)pump_.pump(root_, loop_);
        }
    }
    if (offset != 0) {
        (void)pump_.pump(root_, loop_);
    }
    settle();
    record("automation.type", diagnostics::TraceCategory::Input);
    return {};
}

std::expected<void, harness::ProtocolError> EngineAutomationHost::focus(ui::Node& target) {
    if (!target.focusable() || !pump_.router().focus_manager().request_focus(&target)) {
        return unexpected(error(harness::ProtocolErrorCode::InvalidArgument,
                                "focus target cannot take focus",
                                std::to_string(target.automation_id())));
    }
    settle();
    record("automation.focus", diagnostics::TraceCategory::Input);
    return {};
}

std::expected<void, harness::ProtocolError> EngineAutomationHost::scroll(ui::Node& target,
                                                                         double dx, double dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) {
        return unexpected(error(harness::ProtocolErrorCode::InvalidArgument,
                                "scroll offsets must be finite", "dx/dy"));
    }
    const auto bounds = target.world_bounds();
    if (!finite_bounds(bounds)) {
        return unexpected(error(harness::ProtocolErrorCode::Internal,
                                "scroll target has non-finite bounds", "bounds"));
    }
    // Wheel routing converts platform units to logical pixels (kPixelsPerWheelUnit), so a script's
    // pixel delta is carried as the equivalent wheel unit. The scroll model then clamps it exactly
    // like a real wheel event.
    ui::InputEvent event;
    event.type = ui::InputEventType::Wheel;
    event.timestamp_s = next_event_seconds();
    event.x = bounds.x + bounds.width * 0.5f;
    event.y = bounds.y + bounds.height * 0.5f;
    event.is_primary = true;
    event.dx = static_cast<float>(dx / ui::kPixelsPerWheelUnit);
    event.dy = static_cast<float>(dy / ui::kPixelsPerWheelUnit);
    if (!pump_.queue().push(event)) {
        return unexpected(
            error(harness::ProtocolErrorCode::Internal, "input queue is full", "scroll"));
    }
    (void)pump_.pump(root_, loop_);
    settle();
    record("automation.scroll", diagnostics::TraceCategory::Input);
    return {};
}

std::expected<void, harness::ProtocolError>
EngineAutomationHost::scroll_into_view(ui::Node& target) {
    if (!finite_bounds(target.world_bounds())) {
        return unexpected(error(harness::ProtocolErrorCode::Internal,
                                "scrollIntoView target has non-finite bounds", "bounds"));
    }
    // Unlike a wheel step this moves the scroll containers directly, the way focus does: it is the
    // reveal an assistive technology would request. Already-visible targets change nothing, so the
    // action is idempotent and still succeeds.
    (void)ui::scroll_into_view(target);
    settle();
    record("automation.scrollIntoView", diagnostics::TraceCategory::Input);
    return {};
}

} // namespace tessera::automation
