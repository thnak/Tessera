// SPDX-License-Identifier: MIT
//
// AppHost read-only accessors and one-line forwards to the implementation (frame stats, layout
// counters, runtimes, viewport). Split out of host.cpp, which was over its size budget.

#include "host_impl.hpp"
#include "tessera/app/host.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace tessera::app {

void AppHost::observe_frame_time_ms(double frame_time_ms) {
    observe_frame_time_sample(frame_time_ms, std::nullopt);
}

void AppHost::observe_render_stages(double record_ms, double submit_ms) {
    impl_->last_record_ms = std::isfinite(record_ms) && record_ms > 0.0 ? record_ms : 0.0;
    impl_->last_submit_ms = std::isfinite(submit_ms) && submit_ms > 0.0 ? submit_ms : 0.0;
}

void AppHost::observe_frame_time_sample(double cpu_frame_time_ms,
                                        std::optional<double> gpu_frame_time_ms) {
    // The stage owns the selection rule, the recording and both application rules (see
    // quality_stage.hpp); the host only hands it one observed frame.
    (void)impl_->quality.observe(cpu_frame_time_ms, gpu_frame_time_ms);
}

const runtime::AdaptiveQualitySample& AppHost::adaptive_quality() const {
    return impl_->quality.decision();
}

const runtime::FrameDiagnostics& AppHost::frame_diagnostics() const {
    return impl_->frame_diagnostics;
}

void AppHost::set_allocation_counter(std::size_t (*counter)(void*) noexcept, void* user) {
    impl_->allocation_counter_ = counter;
    impl_->allocation_counter_user_ = user;
    // Re-base on install: allocations before the hook existed are not attributed to a frame the
    // binary never measured, so the first recorded delta starts from the current reading.
    impl_->allocations_reported_ = counter != nullptr ? counter(user) : 0;
}

const ui::paint::PaintCacheStats& AppHost::paint_cache_stats() const {
    return impl_->pipeline->paint_cache_stats();
}

ui::paint::LayerPromotionStats AppHost::layer_promotion_stats() const {
    return impl_->pipeline->layer_promotion_stats();
}

std::uint64_t AppHost::cascade_generation() const {
    impl_->ensure_cascade();
    return impl_->cascade_generation;
}

bool AppHost::frame_due() const {
    return impl_->pipeline->frame_due();
}

ui::layout::LayoutObserverSet& AppHost::layout_observers() {
    return impl_->settle.observers();
}

const ui::layout::LayoutReadModel& AppHost::layout_read_model() const {
    return impl_->settle.read_model();
}

void AppHost::set_post_layout_hook(PostLayoutHook hook, void* user) {
    impl_->post_layout_hook = {hook, user};
}

const ui::layout::SettleTotals& AppHost::layout_settle_totals() const {
    return impl_->settle.totals();
}

const ui::frame::FrameRender& AppHost::last_render() const {
    return impl_->last_render;
}

std::optional<rendering::rhi::Color> AppHost::canvas_color() const {
    return impl_->canvas_color;
}

ui::paint::StyleProvider& AppHost::styles() {
    impl_->ensure_cascade();
    return *impl_->provider;
}

ui::layout::LayoutEngine& AppHost::layout_engine() {
    return impl_->engine;
}

std::size_t AppHost::layout_runs() const {
    return impl_->layout_scheduler.layout_runs();
}

std::size_t AppHost::layout_cache_hits() const {
    return impl_->layout_scheduler.cache_hits();
}

std::size_t AppHost::layout_gate_hits() const {
    return impl_->layout_gate_hits;
}

ui::animation::AnimationRuntime& AppHost::animations() {
    impl_->ensure_cascade(); // starting an animation reads the sheet's `@property` set
    return impl_->animations;
}

ui::frame::InterpolationPaintView AppHost::interpolation_view() const {
    return impl_->pipeline->interpolation_view();
}

ui::animation::SpringRuntime& AppHost::springs() {
    return impl_->pipeline->springs();
}

bool AppHost::add_tick_host(ui::frame::TickHost& host) {
    return impl_->pipeline->add_tick_host(host);
}

bool AppHost::remove_tick_host(const ui::frame::TickHost& host) noexcept {
    return impl_->pipeline->remove_tick_host(host);
}

bool AppHost::add_node_paint_hook(ui::paint::NodePaintHook& hook) {
    return impl_->pipeline->add_node_paint_hook(hook);
}

bool AppHost::remove_node_paint_hook(const ui::paint::NodePaintHook& hook) noexcept {
    return impl_->pipeline->remove_node_paint_hook(hook);
}

void AppHost::notify_device_lost() {
    impl_->pipeline->notify_device_lost();
}

void AppHost::set_node_paint_hook(ui::paint::NodePaintHook* hook) {
    impl_->pipeline->set_node_paint_hook(hook);
}

float AppHost::width() const {
    return impl_->config.width;
}

float AppHost::height() const {
    return impl_->config.height;
}

float AppHost::dpi_scale() const {
    return impl_->config.dpi_scale;
}

rendering::rhi::Extent2D AppHost::target_extent() const {
    return impl_->damage->target();
}

} // namespace tessera::app
