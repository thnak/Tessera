// SPDX-License-Identifier: MIT
//
// Scene bridge of the custom-element core (issue #1432 slice 2); see element_scene_host.hpp for
// the storage, lifetime and update-facts contracts. Every route damages through `damage` (the
// one paint-invalidation choke point, mirroring CanvasHost) and never throws: element failures
// arrive as the ElementHost's `Error` values.

#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_interaction_api.hpp"
#include "tessera/ui/scene/node_metadata_api.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace tessera::element {
namespace {

ui::boundary::Error scene_error(std::string code, const char* operation) {
    ui::boundary::Error error;
    error.code = std::move(code);
    error.message = std::string(operation) + ": node hosts no custom element";
    error.kind = ui::boundary::ErrorClass::Recoverable;
    return error;
}

[[nodiscard]] ui::boundary::Error no_element(const char* operation) {
    return scene_error("TESSERA_ELEMENT_SCENE_NO_ELEMENT", operation);
}

// The logical extent of a node box: the border-box size, non-finite/negative clamped to zero
// (a layout box a test or a damaged frame wrote can hold anything; the element must not).
rendering::rhi::Extent2D logical_extent(const ui::Node& node) noexcept {
    const auto sane = [](float value) noexcept -> float {
        return std::isfinite(value) && value > 0.0f ? value : 0.0f;
    };
    const auto round_up = [](float value) noexcept -> std::uint32_t {
        return static_cast<std::uint32_t>(std::ceil(value));
    };
    return {round_up(sane(node.bounds().width)), round_up(sane(node.bounds().height))};
}

rendering::rhi::Extent2D pixel_extent(rendering::rhi::Extent2D logical, float scale) noexcept {
    const float factor = std::isfinite(scale) && scale > 0.0f ? scale : 1.0f;
    const auto scale_one = [factor](std::uint32_t extent) noexcept -> std::uint32_t {
        const double scaled = static_cast<double>(extent) * static_cast<double>(factor);
        return static_cast<std::uint32_t>(std::ceil(scaled));
    };
    return {scale_one(logical.width), scale_one(logical.height)};
}

[[nodiscard]] bool focused(const ui::Node& node) noexcept {
    return ui::style::has_state(node.pseudo_state(), ui::style::PseudoState::Focus);
}

} // namespace

ElementSceneHost::~ElementSceneHost() {
    // The safe emergency route (see the header contract): remove every installed input binding
    // (the thunk's context names this host, so no binding may outlive it - the CanvasHost rule),
    // then detach every element - each `ElementHost` destructor runs `on_detach` once. The nodes
    // themselves stay alive and plain; no entry dereferences a node past this point. Deferred
    // detach requests and retired tokens die with the members (no thunk is in flight here:
    // destroying the host inside a sink is a caller bug, documented in the header).
    for (Entry& entry : entries_) {
        remove_input_forwarding(entry);
    }
    entries_.clear();
}

std::expected<void, ui::boundary::Error>
ElementSceneHost::register_element(ui::Node& node, const ElementRegistry& registry,
                                   const ElementManifest& manifest, const PropertyBag& props,
                                   const FrameInfo& frame) {
    if (Entry* existing = find(node)) {
        if (existing->host->manifest() != nullptr &&
            existing->host->manifest()->id == manifest.id) {
            return update(node, props, frame); // §9: same id + new props is an update
        }
        // §9: a different id never reuses the instance. Detach the old one exactly once; a
        // detach error is reported but the re-attach still proceeds (the old entry is gone).
        // The old instance's input bindings leave with it (context-checked) before the erase,
        // so a thunk can never reach the dead instance through the node.
        remove_input_forwarding(*existing);
        retire_token(*existing);
        ElementHost* const old_host = existing->host.get();
        auto detached = old_host->detach();
        const std::size_t at = static_cast<std::size_t>(existing - entries_.data());
        entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(at));
        if (!detached) {
            return std::unexpected(detached.error());
        }
    }
    auto host = std::make_unique<ElementHost>(registry);
    CustomElementContext context(manifest, frame);
    // The element may create its manifest-resolved pipeline in `on_attach` (issue #1137); the
    // device is null on a host that never set one, exactly like `render_tick`.
    context.set_device(render_device_);
    if (auto attached = host->attach(manifest, context); !attached) {
        return attached;
    }
    Entry entry;
    entry.node = &node;
    entry.host = std::move(host);
    entry.input_forwarder = std::make_unique<InputForwarder>(InputForwarder{this, &node});
    entries_.push_back(std::move(entry));
    node.set_element_kind(ui::ElementKind::CustomElement);
    // The manifest's `focusable` drives scene focus participation (pointer focus, Tab order),
    // so keyboard/text delivery and `request_focus` can reach the node at all (spec §8).
    node.set_focusable(manifest.focusable);
    install_input_forwarding(entries_.back());
    damage(node);
    return update(node, props, frame);
}

std::expected<void, ui::boundary::Error>
ElementSceneHost::update(ui::Node& node, const PropertyBag& props, const FrameInfo& frame) {
    Entry* entry = find(node);
    if (entry == nullptr) {
        return std::unexpected(no_element("update"));
    }
    ui::boundary::Error reentrant;
    if (refuse_if_rendering(*entry, "update", reentrant)) {
        return std::unexpected(reentrant);
    }
    auto result = entry->host->update(props, logical_extent(node), frame.scale, node.rendered(),
                                      focused(node), frame);
    if (result) {
        // The input frame source (spec §8): forwarded events carry the frame of the last
        // successful update on this entry. The bridge owns no clock.
        entry->frame = frame;
        // A prop/layout change re-arms the onDemand render (slice 5): the next render_tick
        // re-renders, consuming the flag.
        entry->needs_render = true;
        damage(node);
    }
    return result;
}

std::expected<void, ui::boundary::Error> ElementSceneHost::resize(ui::Node& node, float scale) {
    Entry* entry = find(node);
    if (entry == nullptr) {
        return std::unexpected(no_element("resize"));
    }
    ui::boundary::Error reentrant;
    if (refuse_if_rendering(*entry, "resize", reentrant)) {
        return std::unexpected(reentrant);
    }
    const rendering::rhi::Extent2D pixels = pixel_extent(logical_extent(node), scale);
    if (entry->has_pixel_size && entry->last_pixel_size.width == pixels.width &&
        entry->last_pixel_size.height == pixels.height) {
        return {}; // unchanged extent: nothing to forward
    }
    auto result = entry->host->resize(pixels);
    if (result) {
        entry->last_pixel_size = pixels;
        entry->has_pixel_size = true;
        // A pixel-extent change re-arms the onDemand render (the next tick recreates the
        // target at the new extent).
        entry->needs_render = true;
        damage(node);
    }
    return result;
}

std::expected<void, ui::boundary::Error> ElementSceneHost::detach(ui::Node& node) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&node](const Entry& entry) { return entry.node == &node; });
    if (found == entries_.end()) {
        return {}; // idempotent: nothing hosted, nothing to detach
    }
    ui::boundary::Error reentrant;
    if (refuse_if_rendering(*found, "detach", reentrant)) {
        return std::unexpected(reentrant);
    }
    if (thunk_depth_ > 0) {
        // Mid-thunk detach (a sink detaching its own node): erasing the entry would free the
        // `Entry` under the live thunk frame that resolved it. Queue the (node, host) identity
        // for completion when the outermost thunk returns; the caller observes the detach as
        // completed by then (spec §8). A queued identity is a detach no-op on a second call.
        const DeferredDetach pending{&node, found->host.get()};
        const auto already =
            std::ranges::find_if(deferred_detaches_, [&pending](const DeferredDetach& queued) {
                return queued.node == pending.node && queued.host == pending.host;
            });
        if (already == deferred_detaches_.end()) {
            deferred_detaches_.push_back(pending);
        }
        return {};
    }
    return detach_entry(found);
}

std::expected<void, ui::boundary::Error>
ElementSceneHost::detach_entry(std::vector<Entry>::iterator found) {
    // Our bindings and any queued requests leave with the entry (the erase drops the queue);
    // the render state leaves with it too (a synchronous submit already completed, so no
    // frame in flight reads the target — the spec §9 retirement, inline). User bindings on
    // the same node are never the context-checked removals' targets. The entry's token is
    // retired with the entry: outside a thunk no binding loop can hold it, and mid-thunk
    // detaches never reach here (they defer above).
    remove_input_forwarding(*found);
    drop_render_state(*found);
    auto result = found->host->detach();
    damage(*found->node);
    entries_.erase(found);
    return result;
}

void ElementSceneHost::complete_deferred_detaches() {
    complete_detaches_for(nullptr);
}

void ElementSceneHost::complete_pending_detaches() {
    complete_deferred_detaches();
}

void ElementSceneHost::complete_detaches_for(const ui::Node* except) noexcept {
    // Each queued identity re-resolves against the live entries (a re-registered node carries
    // a new host pointer and is left alone); `except` (the node whose binding loop is live)
    // keeps its queue for the embedding loop's `complete_pending_detaches` call.
    std::vector<DeferredDetach> pending = std::move(deferred_detaches_);
    deferred_detaches_.clear();
    for (const DeferredDetach& queued : pending) {
        if (queued.node == except) {
            deferred_detaches_.push_back(queued);
            continue;
        }
        const auto found =
            std::find_if(entries_.begin(), entries_.end(), [&queued](const Entry& candidate) {
                return candidate.node == queued.node && candidate.host.get() == queued.host;
            });
        if (found != entries_.end()) {
            try {
                // The completion has no caller to report the element's own detach result to
                // (the deferred `detach()` already returned success); the entry is gone either
                // way, so the value is observed and deliberately dropped here.
                const auto detached = detach_entry(found);
                (void)detached.has_value();
            } catch (...) {
                // `noexcept` completion (thunk entry): a throwing element body must never
                // unwind through a binding loop; the entry is removed by `detach_entry`'s
                // own ordering regardless (bindings off before the call, erase after).
            }
        }
    }
}

std::expected<void, ui::boundary::Error> ElementSceneHost::park(ui::Node& node) {
    Entry* entry = find(node);
    if (entry == nullptr) {
        return std::unexpected(no_element("park"));
    }
    return entry->host->park();
}

std::expected<void, ui::boundary::Error> ElementSceneHost::unpark(ui::Node& node) {
    Entry* entry = find(node);
    if (entry == nullptr) {
        return std::unexpected(no_element("unpark"));
    }
    return entry->host->unpark();
}

ElementHost* ElementSceneHost::element_host(ui::Node& node) noexcept {
    Entry* entry = find(node);
    return entry != nullptr ? entry->host.get() : nullptr;
}

const ElementHost* ElementSceneHost::element_host(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->host.get() : nullptr;
}

CustomElement* ElementSceneHost::element(ui::Node& node) noexcept {
    ElementHost* host = element_host(node);
    return host != nullptr ? host->instance() : nullptr;
}

const CustomElement* ElementSceneHost::element(const ui::Node& node) const noexcept {
    const ElementHost* host = element_host(node);
    return host != nullptr ? host->instance() : nullptr;
}

bool ElementSceneHost::hosts(const ui::Node& node) const noexcept {
    return find(node) != nullptr;
}

CustomElementSnapshot ElementSceneHost::snapshot(const ui::Node& node) const {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->host->snapshot() : CustomElementSnapshot{};
}

ElementSceneHost::Entry* ElementSceneHost::find(ui::Node& node) noexcept {
    for (Entry& entry : entries_) {
        if (entry.node == &node) {
            return &entry;
        }
    }
    return nullptr;
}

const ElementSceneHost::Entry* ElementSceneHost::find(const ui::Node& node) const noexcept {
    for (const Entry& entry : entries_) {
        if (entry.node == &node) {
            return &entry;
        }
    }
    return nullptr;
}

std::size_t ElementSceneHost::input_installed(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    if (entry == nullptr) {
        return 0;
    }
    std::size_t installed = 0;
    for (std::size_t bit = 0; bit < 32; ++bit) {
        if ((entry->input_bound & (std::uint32_t{1} << bit)) != 0u) {
            ++installed;
        }
    }
    return installed;
}

std::uint64_t ElementSceneHost::dropped_events(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->dropped_events : 0;
}

bool ElementSceneHost::last_default_prevented(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr && entry->last_default_prevented;
}

std::size_t ElementSceneHost::pending_captures(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->pending_captures.size() + entry->pending_releases.size() : 0;
}

bool ElementSceneHost::pending_focus_requested(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr && entry->pending_focus;
}

FrameInfo ElementSceneHost::frame_info(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->frame : FrameInfo{};
}

void ElementSceneHost::retire_token(Entry& entry) {
    // Moves the entry's token into the retirement list instead of freeing it with the entry:
    // an in-flight binding loop (an id-change re-attach inside a sink) still holds the raw
    // context pointer. `retire_forwarder_tokens` frees it once no loop can name it. A null
    // token (never installed) retires nothing.
    if (entry.input_forwarder != nullptr) {
        retired_forwarders_.push_back(std::move(entry.input_forwarder));
    }
}

ElementSceneHost::ThunkDepth::~ThunkDepth() {
    --host.thunk_depth_;
}

void ElementSceneHost::damage(ui::Node& node) noexcept {
    node.mark_dirty(ui::Dirty::Paint | ui::Dirty::Render);
}

} // namespace tessera::element
