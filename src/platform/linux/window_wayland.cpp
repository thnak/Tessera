// SPDX-License-Identifier: MIT
//
// Wayland window backend: xdg-shell toplevel behind hal::Window (issue #155).
//
// A toplevel with the configure/ack handshake, the compositor owned size in WindowMetrics,
// lifecycle and resize events, the wl_display*/wl_surface* pair Vulkan presents through, and close.
// Input is in window_wayland_seat.cpp, IME in window_wayland_text_input.cpp, file drop in
// window_wayland_file_drop.cpp. Not yet: pointer constraints, fractional scale, xdg-decoration,
// xdg_popup, and full-screen requests (a compositor-initiated one is still reported).
//
// window_wayland_shell.cpp owns the xdg-shell role stack, window_wayland_dispatch.cpp the bounded
// libwayland read loop; this file owns the hal::Window shape (metrics, events, visibility, close).

#include "appearance_state.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/hal/window_backdrop.hpp"
#include "window_event_queue.hpp"
#include "window_wayland.hpp"
#include "window_wayland_dispatch.hpp"
#include "window_wayland_internal.hpp"
#include "window_wayland_output.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <span>
#include <thread>
#include <wayland-client.h>

namespace tessera::hal {
namespace {

using detail::EventQueue;
using detail::WaylandConfigureState;
using detail::WaylandConnection;
using detail::WaylandShell;

// The whole bring-up (registry globals + the initial configure sequence) is bounded: a compositor
// that never answers fails the window instead of parking the UI thread (ADR-021); two seconds is
// generous for a loaded machine.
constexpr double kBringUpTimeoutSeconds = 2.0;

// One diagnostic for every unsupported Wayland bring-up (the caller may still fall back to X11).
void report_unsupported(const char* reason) {
    std::fprintf(stderr, "TESSERA_WINDOW_WAYLAND_UNSUPPORTED: %s\n", reason);
}

} // namespace

class WaylandWindow final : public Window, public detail::WaylandPeer {
public:
    WaylandWindow(detail::WaylandConnection& connection, detail::WaylandOutputs& outputs,
                  detail::AppearanceState& appearance)
        : connection_(&connection),
          outputs_(&outputs),
          appearance_(&appearance),
          owner_thread_(std::this_thread::get_id()) {}

    ~WaylandWindow() override;

    WaylandWindow(const WaylandWindow&) = delete;
    WaylandWindow& operator=(const WaylandWindow&) = delete;

    bool create(const WindowDesc& desc);

    // WaylandPeer (ADR-142): the platform dispatches the shared connection once and calls these.
    void wayland_after_dispatch(bool connection_ok) override;
    [[nodiscard]] bool wayland_has_pending_events() const override;
    [[nodiscard]] double wayland_next_deadline_seconds() const override;

    [[nodiscard]] WindowMetrics metrics() const override;
    [[nodiscard]] WindowSystem window_system() const noexcept override {
        return WindowSystem::Wayland;
    }
    [[nodiscard]] NativeWindowHandle native_handle() const override {
        return {connection_->display(), surface_};
    }
    std::size_t poll_events(std::span<WindowEvent> events) override;
    void set_input_queue(ui::InputQueue* queue) override {
        shell_.set_input_queue(queue);
    }
    void show() override;
    void hide() override;
    void request_redraw() override;
    void close() override;
    void set_caption_regions(std::span<const CaptionRegion> regions) override;
    void set_title(std::string_view title) override {
        shell_.set_title(title);
    }
    void set_cursor(CursorShape shape) override {
        shell_.seat().set_cursor(shape);
    }
    void set_file_drop_enabled(bool enabled) override {
        shell_.file_drop().set_enabled(enabled);
    }
    [[nodiscard]] bool supports_file_drop() const noexcept override {
        return true;
    }
    [[nodiscard]] bool supports_cursor() const noexcept override {
        return shell_.seat().supports_cursor();
    }
    void set_text_input_rect(const TextInputRect& rect) override {
        shell_.text_input().set_cursor_rect(rect.x, rect.y, rect.width, rect.height);
    }
    void set_text_input_surrounding(const TextInputSurrounding& surrounding) override {
        shell_.text_input().set_surrounding(surrounding.text, surrounding.cursor,
                                            surrounding.anchor);
    }
    void set_text_input_purpose(TextInputPurpose purpose) override {
        shell_.text_input().set_purpose(purpose);
    }

private:
    // Publishes the newest configure sequence into the metrics/state and queues the normalized
    // events. Runs from pump(), outside the protocol callbacks.
    void apply_configure(const WaylandConfigureState& configure);
    void enqueue(WindowEventType type);
    void request_close();
    // Raises one DisplayChanged when the shared output topology moved since the last sync.
    void sync_output_change();
    // One bounded bring-up slice. False when the connection ended or the deadline passed.
    [[nodiscard]] bool wait_once(double deadline);
    [[nodiscard]] std::uint32_t resolved_width() const;
    [[nodiscard]] std::uint32_t resolved_height() const;

    detail::WaylandConnection* connection_ = nullptr;
    detail::WaylandOutputs* outputs_ = nullptr;
    detail::AppearanceState* appearance_ = nullptr;
    detail::WaylandShell shell_;
    wl_surface* surface_ = nullptr;
    std::thread::id owner_thread_;
    EventQueue events_;
    // Client-chosen size: the compositor's configure falls back to it when it delegates the size
    // (a zero width/height in xdg_toplevel.configure).
    std::uint32_t preferred_width_ = 0;
    std::uint32_t preferred_height_ = 0;
    std::uint32_t configured_width_ = 0;
    std::uint32_t configured_height_ = 0;
    std::array<CaptionRegion, kMaxCaptionRegions> caption_regions_{};
    std::uint8_t caption_region_count_ = 0;
    BackdropResolution backdrop_{};
    // The last shared output/appearance generations this window observed (ADR-142 landing 3).
    std::uint64_t output_generation_ = 0;
    std::uint64_t appearance_generation_ = 0;
    bool configured_ = false;
    bool initializing_ = true;
    bool mapped_ = false;
    bool focused_ = false;
    bool occluded_ = false;
    bool fullscreen_ = false;
    bool redraw_pending_ = false;
    bool close_posted_ = false;
    bool close_requested_ = false;
    bool close_delivered_ = false;
    bool peer_registered_ = false;
};

bool WaylandWindow::wait_once(double deadline) {
    if (connection_ == nullptr || !connection_->wait_once(deadline)) {
        return false;
    }
    if (shell_.consume_close_request()) {
        request_close();
    }
    // Any listener the dispatch invoked recorded an xdg-shell configure sequence; publish it now,
    // outside the protocol callback, so no user-visible work happens on the compositor's stack.
    if (const WaylandConfigureState* configure = shell_.consume_configure()) {
        apply_configure(*configure);
    }
    sync_output_change();
    return true;
}

bool WaylandWindow::create(const WindowDesc& desc) {
    if (desc.width == 0 || desc.height == 0) {
        return false;
    }
    preferred_width_ = desc.width;
    preferred_height_ = desc.height;
    if (connection_ == nullptr || connection_->display() == nullptr) {
        report_unsupported("cannot connect to the Wayland compositor (WAYLAND_DISPLAY)");
        return false;
    }
    if (!shell_.connect(connection_->display())) {
        report_unsupported("cannot create the wl_registry");
        shell_.destroy();
        return false;
    }

    // Bring-up is one bounded loop: wait for the wl_compositor/xdg_wm_base globals, create the role
    // stack, wait for the initial configure. A compositor without xdg-shell is reported once.
    const double deadline = steady_now_seconds() + kBringUpTimeoutSeconds;
    while (!shell_.globals_ready()) {
        if (!wait_once(deadline) || steady_now_seconds() >= deadline) {
            report_unsupported("the compositor has no usable wl_compositor/xdg_wm_base global");
            shell_.destroy();
            return false;
        }
    }
    if (!shell_.create_roles(desc.title.c_str())) {
        report_unsupported("cannot create the xdg_toplevel role");
        shell_.destroy();
        return false;
    }
    surface_ = shell_.surface();
    if (outputs_ != nullptr) {
        outputs_->watch_surface(surface_);
    }
    while (!shell_.configured()) {
        if (!wait_once(deadline) || steady_now_seconds() >= deadline) {
            report_unsupported("the compositor sent no xdg_surface configure");
            shell_.destroy();
            surface_ = nullptr;
            return false;
        }
    }

    // The OS backdrop resolution (glass-v1.md section 6): a Wayland surface can composite per-pixel
    // alpha; no ext-background-effect-v1 global is bound this slice, so a named blur material falls
    // back and `auto` resolves to no material (both are the documented outcomes).
    BackdropCapabilities capabilities;
    capabilities.platform = BackdropPlatform::Wayland;
    capabilities.per_pixel_alpha = true;
    backdrop_ = resolve_window_backdrop(desc.backdrop, desc.transparent, capabilities);

    // Creation-time state is state, not events: like the X11 backend, drain what the configure
    // handshake produced and start the run with a clean queue.
    if (!connection_->pump()) {
        request_close();
    }
    shell_.seat().tick();
    initializing_ = false;
    events_.clear();
    redraw_pending_ = false;
    mapped_ = desc.visible;
    // The initial topology and appearance batch are state, not events (ADR-142 landing 3): the
    // platform owns both sources, so baseline their generations after bring-up dispatched them.
    output_generation_ = outputs_ != nullptr ? outputs_->change_generation() : 0;
    appearance_generation_ = appearance_ != nullptr ? appearance_->generation() : 0;
    connection_->add_peer(this);
    peer_registered_ = true;
    return true;
}

WaylandWindow::~WaylandWindow() {
    if (outputs_ != nullptr && surface_ != nullptr) {
        outputs_->unwatch_surface(surface_);
    }
    if (connection_ == nullptr || connection_->display() == nullptr) {
        return;
    }
    // The connection belongs to the platform and outlives every window. A foreign-thread
    // destructor still unregisters nothing (the platform is UI-thread bound); the owning thread
    // destroys on its own loop.
    if (std::this_thread::get_id() != owner_thread_) {
        return;
    }
    if (peer_registered_) {
        connection_->remove_peer(this);
        peer_registered_ = false;
    }
    shell_.destroy();
    surface_ = nullptr;
}

std::uint32_t WaylandWindow::resolved_width() const {
    return configured_width_ != 0 ? configured_width_ : preferred_width_;
}

std::uint32_t WaylandWindow::resolved_height() const {
    return configured_height_ != 0 ? configured_height_ : preferred_height_;
}

WindowMetrics WaylandWindow::metrics() const {
    WindowMetrics metrics;
    if (connection_ == nullptr || connection_->display() == nullptr) {
        metrics.focused = false;
        return metrics;
    }
    // Integer scale 1.0: no scale source is read from the wl_output yet (a follow-up), so physical
    // == logical; the output is bound for its subpixel layout only (issue #504).
    metrics.logical_width = resolved_width();
    metrics.logical_height = resolved_height();
    metrics.physical_width = metrics.logical_width;
    metrics.physical_height = metrics.logical_height;
    metrics.dpi_scale = 1.0f;
    metrics.focused = focused_;
    metrics.occluded = occluded_;
    metrics.fullscreen = fullscreen_;
    metrics.backdrop = backdrop_.material;
    metrics.transparent = backdrop_.transparent;
    metrics.backdrop_fallback = backdrop_.fallback;
    metrics.caption_region_count = caption_region_count_;
    metrics.caption_regions = caption_regions_;
    metrics.pixel_geometry =
        outputs_ != nullptr ? outputs_->pixel_geometry(surface_) : PixelGeometry::Unknown;
    metrics.cursor = shell_.seat().cursor_shape();
    // xdg-shell has no minimized state (a compositor unmaps or suspends instead), so `minimized`
    // stays false and a suspended toplevel is reported as occluded.
    return metrics;
}

void WaylandWindow::enqueue(WindowEventType type) {
    if (initializing_) {
        return;
    }
    WindowEvent event;
    event.type = type;
    event.metrics = metrics();
    events_.push(event);
}

void WaylandWindow::request_close() {
    if (close_requested_) {
        return;
    }
    close_requested_ = true;
    close_delivered_ = false;
    enqueue(WindowEventType::Close);
}

void WaylandWindow::sync_output_change() {
    if (outputs_ == nullptr) {
        return;
    }
    const std::uint64_t generation = outputs_->change_generation();
    if (generation != output_generation_) {
        output_generation_ = generation;
        enqueue(WindowEventType::DisplayChanged);
    }
}

void WaylandWindow::apply_configure(const WaylandConfigureState& configure) {
    // The compositor owns the size: a positive configure wins, a zero one delegates the choice to
    // the client, which is what `preferred_width_/height_` remember.
    const std::uint32_t width =
        configure.width > 0 ? static_cast<std::uint32_t>(configure.width) : preferred_width_;
    const std::uint32_t height =
        configure.height > 0 ? static_cast<std::uint32_t>(configure.height) : preferred_height_;
    const bool size_changed =
        !configured_ || width != configured_width_ || height != configured_height_;
    configured_ = true;
    configured_width_ = width;
    configured_height_ = height;
    if (size_changed) {
        enqueue(WindowEventType::Resize);
    }
    if (configure.activated != focused_) {
        focused_ = configure.activated;
        enqueue(focused_ ? WindowEventType::Focus : WindowEventType::Blur);
    }
    if (configure.suspended != occluded_) {
        occluded_ = configure.suspended;
        // "suspended" is the compositor's "not being repainted" state: another window covers this
        // one, the outputs are off, or the screen is locked. It pauses the frame loop and resumes
        // it on the cleared state, which is what Occluded/Restored mean to the runtime.
        enqueue(occluded_ ? WindowEventType::Occluded : WindowEventType::Restored);
    }
    fullscreen_ = configure.fullscreen;
}

void WaylandWindow::wayland_after_dispatch(bool connection_ok) {
    if (!connection_ok || connection_ == nullptr || connection_->lost()) {
        // A lost connection is a Close: the caller must not keep polling a dead compositor.
        request_close();
        return;
    }
    if (shell_.consume_close_request()) {
        request_close();
    }
    if (const WaylandConfigureState* configure = shell_.consume_configure()) {
        apply_configure(*configure);
    }
    sync_output_change();
    // Key repeat is client-side: due repeats are queued before pending input is checked.
    shell_.seat().tick();
    shell_.file_drop().tick();
}

bool WaylandWindow::wayland_has_pending_events() const {
    const bool output_pending =
        outputs_ != nullptr && outputs_->change_generation() != output_generation_;
    const bool appearance_pending =
        appearance_ != nullptr &&
        (appearance_->change_pending() || appearance_->has_change(appearance_generation_));
    return events_.count() > 0 || (close_requested_ && !close_delivered_) || redraw_pending_ ||
           shell_.seat().pending() || output_pending || appearance_pending;
}

double WaylandWindow::wayland_next_deadline_seconds() const {
    const double next =
        std::min(shell_.seat().repeat_deadline(), shell_.file_drop().next_deadline());
    const double now = steady_now_seconds();
    return next > now ? next - now : (std::isfinite(next) ? 0.0 : next);
}

std::size_t WaylandWindow::poll_events(std::span<WindowEvent> events) {
    if (connection_ != nullptr) {
        connection_->dispatch_all();
    }
    // The dispatch loop invokes listeners; drain any configure sequence it published.
    if (const WaylandConfigureState* configure = shell_.consume_configure()) {
        apply_configure(*configure);
    }
    sync_output_change();
    // The platform's one appearance source reports on its own thread; here it becomes a normalized
    // event at the poll boundary, like the Win32 and X11 backends (one per observed change; the
    // owner re-reads `Platform::appearance()`).
    if (appearance_ != nullptr) {
        const std::uint64_t generation = appearance_->generation();
        if (generation != appearance_generation_) {
            appearance_generation_ = generation;
            enqueue(WindowEventType::ThemeChanged);
        }
    }
    const std::size_t copied = events_.copy_to(events);
    for (std::size_t i = 0; i < copied; ++i) {
        if (events[i].type == WindowEventType::Close) {
            close_delivered_ = true;
        }
    }
    // A redraw wake is consumed by the poll that observes it; the runtime draws after polling.
    redraw_pending_ = false;
    return copied;
}

void WaylandWindow::show() {
    if (connection_ == nullptr || connection_->display() == nullptr || surface_ == nullptr ||
        mapped_ || std::this_thread::get_id() != owner_thread_) {
        return;
    }
    // Logical visibility: the surface maps when the first frame is presented, because the Vulkan
    // swapchain image is the buffer this surface gets (no wl_shm placeholder buffer is allocated).
    mapped_ = true;
    wl_surface_commit(surface_);
    connection_->pump();
}

void WaylandWindow::hide() {
    if (connection_ == nullptr || connection_->display() == nullptr || surface_ == nullptr ||
        !mapped_ || std::this_thread::get_id() != owner_thread_) {
        return;
    }
    // A null-buffer attach unmaps the surface and destroys the presented content, which is the
    // documented Wayland "hidden window" state.
    wl_surface_attach(surface_, nullptr, 0, 0);
    wl_surface_commit(surface_);
    connection_->pump();
    mapped_ = false;
    focused_ = false;
    redraw_pending_ = false;
}

void WaylandWindow::request_redraw() {
    if (connection_ == nullptr || connection_->display() == nullptr || surface_ == nullptr ||
        !mapped_ || std::this_thread::get_id() != owner_thread_) {
        // A hidden window has nothing to repaint; the first presented frame maps the surface.
        return;
    }
    // Wayland has no "invalidate this rectangle" request: the redraw wake is the normalized
    // redraw_pending_ flag read by poll_events(), and the runtime draws a frame.
    redraw_pending_ = true;
}

void WaylandWindow::close() {
    if (connection_ == nullptr || connection_->display() == nullptr || close_posted_ ||
        std::this_thread::get_id() != owner_thread_) {
        return;
    }
    // xdg_toplevel has no close request: a graceful close is the app asking the window to shut
    // down, and xdg_toplevel.close from the compositor takes the same path.
    close_posted_ = true;
    request_close();
}

void WaylandWindow::set_caption_regions(std::span<const CaptionRegion> regions) {
    caption_regions_ = make_caption_regions(regions, caption_region_count_);
    // Stored and reported through the metrics for the engine and the deterministic dump. Wayland
    // server-side decorations are the compositor's (xdg-decoration is not bound this slice), so the
    // platform's own chrome and hit test stay.
}

std::unique_ptr<Window> detail::create_wayland_window(WaylandConnection& connection,
                                                      detail::WaylandOutputs& outputs,
                                                      detail::AppearanceState& appearance,
                                                      const WindowDesc& desc) {
    auto window = std::make_unique<WaylandWindow>(connection, outputs, appearance);
    if (!window->create(desc)) {
        return nullptr;
    }
    return window;
}

} // namespace tessera::hal
