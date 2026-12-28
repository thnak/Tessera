// SPDX-License-Identifier: MIT
//
// The group's side of the optional-pipeline pre-warm (ADR-145): the accessors a window asks for the
// transition pipelines and the pump after a presented frame. Split out of window_device.cpp so that
// file stays inside its size budget.

#include "pipeline_cache_service.hpp"
#include "tessera/app/window_device.hpp"
#include "window_internal.hpp"

#include <cstddef>
#include <exception>

namespace tessera::app {

rhi::Pipeline* WindowDevice::view_transition_pipeline() noexcept {
    // ADR-145: owned by the pipeline cache service, which either builds it synchronously (no cache
    // directory) or pre-warms it after the first frame.
    if (pipeline_cache_ == nullptr) {
        return nullptr;
    }
    pipeline_cache_->collect_ready();
    return pipeline_cache_->view_transition();
}

rhi::Pipeline* WindowDevice::shared_element_pipeline() noexcept {
    if (pipeline_cache_ == nullptr) {
        return nullptr;
    }
    pipeline_cache_->collect_ready();
    return pipeline_cache_->shared_element();
}

void WindowDevice::service_pipeline_cache(std::size_t presented) {
    if (pipeline_cache_ == nullptr || presented == 0) {
        return;
    }
    // Starts the optional build after the first presented frame and installs it between frames.
    // Allocation-free when nothing is ready.
    pipeline_cache_->on_frame_presented();
}

bool WindowDevice::ensure_lcd_pipeline() {
    if (lcd_pipeline_ == nullptr && !lcd_refused_ && renderer_ != nullptr) {
        try {
            lcd_pipeline_ =
                detail::create_lcd_pipeline(*device_, format_, presentation_sample_count_);
        } catch (const std::exception&) {
            lcd_pipeline_ = nullptr; // grayscale text, as on a device without the blend
        }
        lcd_refused_ = lcd_pipeline_ == nullptr;
        renderer_->set_lcd_pipeline(lcd_pipeline_.get());
    }
    return lcd_pipeline_ != nullptr;
}

bool WindowDevice::ensure_nv12_pipeline() {
    if (nv12_pipeline_ != nullptr) {
        return true;
    }
    if (renderer_ == nullptr || !device_->external_texture_caps().nv12_sampling) {
        return false;
    }
    nv12_pipeline_ = detail::create_nv12_pipeline(*device_, format_, presentation_sample_count_);
    renderer_->set_nv12_pipeline(nv12_pipeline_.get());
    return nv12_pipeline_ != nullptr;
}

} // namespace tessera::app
