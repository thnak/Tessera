// SPDX-License-Identifier: MIT
//
// The wl_output globals of the Wayland backend (issue #504; ADR-142 landing 3).
//
// The process platform owns the one wl_output registry subscription and this shared table; windows
// borrow it, watch their own surface's `enter`/`leave`, and read the subpixel layout, monitor list
// and refresh from it. Nothing is per window except the surface association: `pixel_geometry()`
// answers from the output the surface overlaps, or from the sole output when exactly one exists,
// and `Unknown` for an ambiguous or unanswered topology - never a stripe taken from an arbitrary
// monitor.
//
// Everything runs on the owning thread, from the dispatch that invokes the listeners, and holds no
// allocation: the tables are fixed arrays (a desktop with more outputs or surfaces than the cap
// ignores the extras, which only costs them an `Unknown` answer).

#pragma once

#include "tessera/hal/display.hpp"
#include "tessera/hal/system_event.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

struct wl_display;
struct wl_output;
struct wl_registry;
struct wl_surface;

namespace tessera::hal::detail {

// One display-configuration change observed by the process's wl_output registry (ADR-142 landing
// 4): the platform drains these and turns them into SystemEvents. `display` is the wl_output global
// name, the same id `displays()` reports.
struct WaylandDisplayChange {
    OsEventType type = OsEventType::DisplayChanged;
    DisplayId display = kNoDisplayId;
};

class WaylandOutputs final {
public:
    WaylandOutputs() = default;
    ~WaylandOutputs();

    WaylandOutputs(const WaylandOutputs&) = delete;
    WaylandOutputs& operator=(const WaylandOutputs&) = delete;

    // Creates the process's one wl_registry for wl_output globals and binds them as the compositor
    // advertises them. The caller dispatches the shared display (the platform pump or window
    // bring-up) to receive them.
    bool connect(wl_display* display) noexcept;

    // Binds a `wl_output` global. Called from the registry listener with the global's `name`.
    void bind(wl_registry* registry, std::uint32_t name, std::uint32_t version);

    // The registry removed a global: drops the output when `name` was one.
    void remove(std::uint32_t name);

    // Starts listening for the surface's `enter`/`leave` so the window knows its output.
    void watch_surface(wl_surface* surface);
    // Stops tracking a window's surface before it is destroyed.
    void unwatch_surface(wl_surface* surface);

    // The subpixel layout of the output the surface is on (see the file header).
    [[nodiscard]] PixelGeometry pixel_geometry(const wl_surface* surface) const noexcept;

    // The monitor list (issue #506): one entry per bound output that has reported its geometry,
    // in registry order, at most `out.size()`. Returns the count written. `bounds` is in logical
    // pixels (the mode divided by the integer output scale), `physical_*` is the current mode.
    [[nodiscard]] std::size_t displays(std::span<DisplayInfo> out) const noexcept;

    // Monotonic change counter: incremented once per output property batch, topology add/remove
    // and surface output move. A window that last saw a different value raises `DisplayChanged`.
    [[nodiscard]] std::uint64_t change_generation() const noexcept {
        return generation_;
    }

    // Drains the process-level display-configuration changes since the last call (bounded ring,
    // oldest kept on overflow): DisplayAdded when an output first becomes described, DisplayChanged
    // for a later property batch on it, DisplayRemoved when it leaves. Surface enter/leave is a
    // per-window concern and does not appear here. Returns the count written.
    std::size_t take_display_changes(std::span<WaylandDisplayChange> out) noexcept;

    // Destroys the registry and every bound wl_output. Safe twice.
    void destroy() noexcept;

    static constexpr std::size_t kMaxOutputs = 8;
    static constexpr std::size_t kMaxSurfaces = 8;
    static constexpr std::size_t kMaxDisplayChanges = 16;

private:
    friend struct WaylandOutputCallbacks;
    friend struct WaylandOutputRegistryCallbacks;

    struct Slot {
        wl_output* output = nullptr;
        std::uint32_t name = 0;
        PixelGeometry geometry = PixelGeometry::Unknown;
        std::uint32_t version = 0;
        // True once the first `geometry` event arrived; an output that has said nothing is not
        // listed.
        bool ready = false;
        // True once the first batch settled and the output was published as added.
        bool published = false;
        // A property changed since the last `done`; `done` (version 2) publishes the batch.
        bool pending = false;
        std::int32_t x = 0;
        std::int32_t y = 0;
        std::uint32_t transform = 0;
        std::int32_t mode_width = 0;
        std::int32_t mode_height = 0;
        std::int32_t refresh_mhz = 0;
        std::int32_t scale = 1;
        bool scale_seen = false;
        std::array<char, kMaxDisplayNameBytes> label{};
    };

    struct SurfaceSlot {
        wl_surface* surface = nullptr;
        const wl_output* current = nullptr;
    };

    struct GeometryEvent {
        std::int32_t x;
        std::int32_t y;
        std::int32_t subpixel;
        std::int32_t transform;
        const char* make;
        const char* model;
    };

    void on_geometry(wl_output* output, const GeometryEvent& event);
    void on_mode(wl_output* output, std::uint32_t flags, std::int32_t width, std::int32_t height,
                 std::int32_t refresh_mhz);
    void on_scale(wl_output* output, std::int32_t factor);
    void on_done(wl_output* output);
    void settle(Slot& slot);
    void push_display_change(OsEventType type, DisplayId display) noexcept;
    void on_surface_enter(wl_surface* surface, wl_output* output);
    void on_surface_leave(wl_surface* surface, wl_output* output);
    [[nodiscard]] Slot* find(const wl_output* output) noexcept;
    [[nodiscard]] const Slot* find(const wl_output* output) const noexcept;
    [[nodiscard]] SurfaceSlot* find_surface(const wl_surface* surface) noexcept;
    [[nodiscard]] const SurfaceSlot* find_surface(const wl_surface* surface) const noexcept;

    std::array<Slot, kMaxOutputs> slots_{};
    std::array<SurfaceSlot, kMaxSurfaces> surfaces_{};
    std::array<WaylandDisplayChange, kMaxDisplayChanges> changes_{};
    std::size_t change_head_ = 0;
    std::size_t change_count_ = 0;
    wl_registry* registry_ = nullptr;
    std::uint64_t generation_ = 0;
};

} // namespace tessera::hal::detail
