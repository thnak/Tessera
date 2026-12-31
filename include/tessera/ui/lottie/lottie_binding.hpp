// SPDX-License-Identifier: MIT
//
// `LottieBinding`: one `<Lottie>` of a component (docs/specs/components/Lottie.md). The generated
// base owns one per element, builds it under the element's node, writes the props from every
// `apply_state()` and drives it through the behavior seam, as it does a `MediaBinding`.
//
// It paints only between `attach` and `detach`, with the `ContentHost` of the window. Time is the
// runtime clock the ticks bring: it asks for the next tick only while the picture will change and
// is on screen, so a paused, finished, hidden or scrolled-away animation wakes and presents
// nothing. Handlers run in `tick` only. UI thread only: the document is decoded and rasterized on
// the host's content executor, one task at a time, so a frame appears some time after it is due and
// a slow document drops frames instead of stalling the UI.

#pragma once

#include "tessera/ui/behavior/behavior.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

namespace tessera::ui {
class Node;
} // namespace tessera::ui

namespace tessera::ui::paint {
class NodePaintHook;
} // namespace tessera::ui::paint

namespace tessera::rendering::path {
enum class LottieError : std::uint8_t;
} // namespace tessera::rendering::path

namespace tessera::ui::lottie {

enum class LottieEventKind : std::uint8_t { Complete, Error };

class LottieBinding final {
public:
    using Handler = void (*)(void* context);

    LottieBinding();
    ~LottieBinding();
    LottieBinding(const LottieBinding&) = delete;
    LottieBinding& operator=(const LottieBinding&) = delete;

    // Takes `host` as the element's box. A second call (a conditional branch that came back) starts
    // again under the new node; the props and the handlers stay.
    void build(Node& host);
    void on(LottieEventKind event, Handler handler, void* context);

    // --- props ---------------------------------------------------------------------------------
    // Written as often as the owner likes; only a changed value does something.
    void set_src(std::string_view asset);
    // Controlled: the prop is the truth.
    void set_playing(bool playing);
    void set_default_playing(bool playing);
    void set_loop(bool loop);
    void set_speed(double speed);
    void set_segment_start(double frame);
    void set_segment_end(double frame);
    void set_marker(std::string_view name);
    void set_fit(std::string_view fit);

    // --- behavior seam -------------------------------------------------------------------------
    void attach(const behavior::Services& services);
    void tick(double now_s);
    void detach();

    // --- queries -------------------------------------------------------------------------------
    // The composition frame on screen; empty before a document is decoded.
    [[nodiscard]] std::optional<double> frame() const noexcept;
    // Why the animation cannot be shown.
    [[nodiscard]] std::optional<rendering::path::LottieError> error() const noexcept;
    // The paint hook registered while attached.
    [[nodiscard]] const paint::NodePaintHook& paint_hook() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::ui::lottie
