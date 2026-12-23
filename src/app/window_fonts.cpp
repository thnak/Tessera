// SPDX-License-Identifier: MIT
//
// The first-frame hold while the group's faces load (issue #1859, ADR-147 decision 4): the group
// side that finishes the text stack when the load lands, and the window side that adopts it.

#include "font_load.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "window_image.hpp"
#include "window_impl.hpp"
#include "window_vector.hpp"
#include "window_view_transition.hpp"

#include <exception>
#include <stdexcept>

namespace tessera::app {

detail::GroupFonts& WindowDevice::group_fonts() {
    if (fonts_ == nullptr) {
        fonts_ = std::make_unique<detail::GroupFonts>(
            [](void* context) { static_cast<hal::Platform*>(context)->wake(); }, platform_.get());
    }
    return *fonts_;
}

bool WindowDevice::fonts_loading() const noexcept {
    return fonts_ != nullptr && fonts_->loading();
}

bool WindowDevice::fonts_failed() const noexcept {
    return fonts_ != nullptr && fonts_->failed();
}

void WindowDevice::throw_if_fonts_failed() {
    if (fonts_ == nullptr) {
        return;
    }
    if (const std::optional<std::string> error = fonts_->take_error()) {
        throw std::runtime_error(*error);
    }
}

// The text stack and the sink that borrows it, once the faces exist. The renderer, vector and image
// stacks of this device generation are already built.
void WindowDevice::finish_text_presentation() {
    // The text stack owns the glyph atlas textures, so it is recreated with the device generation
    // instead of reusing an atlas whose images died with the old device. The faces are the group's.
    text_ = std::make_unique<detail::TextStack>(*device_, group_fonts().faces(), true);
    text_->renderer->set_glyph_page(glyph_page_);
    sink_ = std::make_unique<ui::paint::Batched2DSink>(
        *renderer_, text_->renderer.get(), text_->shaper.get(),
        vector_->available() ? vector_->config(1.0f) : ui::paint::VectorPaintConfig{},
        image_->available() ? image_->config(1.0f) : ui::paint::ImagePaintConfig{});
}

void WindowDevice::poll_fonts() {
    if (fonts_ == nullptr || !fonts_->poll()) {
        return;
    }
    // Without a presentation (a lost device) the next `ensure_presentation` builds the stack.
    if (fonts_->ready() && renderer_ != nullptr) {
        finish_text_presentation();
    }
    if (fonts_->failed() && run_mode_ != RunMode::None) {
        platform_->stop(); // `run`/`run_windows` throw once the loop has returned
    }
    for (std::size_t index = 0; index < window_list_size_; ++index) {
        if (WindowHost* const window = windows_[index];
            window != nullptr && window->impl_ != nullptr) {
            window->impl_->settle_fonts();
        }
    }
}

// Ends the hold: with the faces, lay out and paint the first frame; with a failed load, make the
// window unavailable (the driver throws the error, as construction did before the load moved).
void WindowHost::Impl::settle_fonts() {
    if (!font_hold.active) {
        return;
    }
    if (group->fonts_failed()) {
        available = false;
        return;
    }
    if (text() == nullptr || host == nullptr) {
        return;
    }
    font_hold.active = false;
    font_hold.frame_due = true;
    if (font_hold.measurer != nullptr) {
        font_hold.measurer->install(text()->measurer);
    }
    host->set_selection_metrics(text()->paint_metrics.get());
    apply_aa_policy(window->metrics());
    if (view_transition != nullptr) {
        view_transition->init();
    }
    last_tick_seconds_ = hal::steady_now_seconds();
    host->request_full_repaint();
    loop->mark_render_dirty();
}

} // namespace tessera::app
