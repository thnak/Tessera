// SPDX-License-Identifier: MIT

#include "host_impl.hpp"
#include "tessera/app/host.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/hal/safe_area.hpp"
#include "tessera/runtime/frame_time_source.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scrollbar.hpp"
#include "tessera/ui/scene/text_wrap.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/stylesheet/ua_stylesheet.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::app {
namespace {

constexpr float kMinExtent = 1.0f;
constexpr float kMaxExtent = 65535.0f;

float checked_extent(float value, const char* name) {
    if (!std::isfinite(value) || value < kMinExtent || value > kMaxExtent) {
        throw std::invalid_argument(std::string("app host: invalid ") + name);
    }
    return value;
}

float checked_scale(float value) {
    if (!std::isfinite(value) || value <= 0.0f || value > 8.0f) {
        throw std::invalid_argument("app host: invalid dpi scale");
    }
    return value;
}

// Marks every SafeArea node for layout: their padding or margin comes from the host's insets, which
// no style or scene mutation reports.
void mark_safe_area_nodes(ui::Node& node) {
    if (ui::style::is_safe_area_node(node)) {
        node.mark_dirty(ui::Dirty::Layout);
    }
    for (const auto& child : node.live_children()) {
        mark_safe_area_nodes(*child);
    }
}

// `mark_subtree()` lives in host_viewport.cpp beside `extent_for()`: both are shared with the
// viewport half of a resize, and this file is over its size budget. `build_layout_input()` and
// `run_layout_pass()` live in host_layout_gate.cpp for the same reason.

bool has_inline_style(const ui::Node& node, std::string_view name) {
    for (const ui::Node::InlineStyleDeclaration& declaration : node.inline_style()) {
        if (declaration.name() == name) {
            return true;
        }
    }
    return false;
}

// The public policy struct and the runtime's private controller config carry the same six fields;
// this is the one place that converts between them, so a new key is added once.
runtime::AdaptiveQualityConfig quality_controller_config(const AdaptiveQualityPolicy& policy) {
    runtime::AdaptiveQualityConfig config;
    config.adaptive_quality = policy.adaptive_quality;
    config.power_policy = policy.power_policy;
    config.render_scale = policy.render_scale;
    config.min_render_scale = policy.min_render_scale;
    config.frame_budget_ms = policy.frame_budget_ms;
    config.target_fps = policy.target_fps;
    config.max_fps = policy.max_fps;
    config.refresh_hz = policy.refresh_hz;
    return config;
}

} // namespace

AppHost::Impl::Impl(ui::Node& root, ui::style::CompiledStyleSheet sheet, runtime::RuntimeLoop& loop,
                    HostConfig config)
    : root(root),
      base_sheet(std::move(sheet)),
      sheet(base_sheet),
      loop(loop),
      config(config),
      scroll_physics(ui::resolve_scroll_physics(
          config.scroll_platform, config.scroll_physics ? &*config.scroll_physics : nullptr)),
      engine(config.text_measurer),
      damage(std::make_unique<rendering::DamageAccumulator>(
          rendering::DamageConfig{detail::extent_for(config.width, config.height, config.dpi_scale),
                                  config.damage_max_rects})),
      // A decision either changes pixels (reduced effects, so a full repaint covers it) or stops
      // animations (so resuming has to wake an idle loop). Both rules live in the stage.
      quality(detail::QualityStageContext{&scene_has_blurred_shadow_callback,
                                          &non_essential_animations_callback,
                                          &set_reduce_effects_callback,
                                          &set_animations_paused_callback, &frame_diagnostics,
                                          this},
              quality_controller_config(config.adaptive_quality)) {
    // The OS appearance the window reported at creation (issue #187), and the media context the
    // very first cascade resolves against. The context is the WINDOW, not a default rectangle
    // (issue #436): `@media (max-width: 600px)` and the viewport units must see the size the app
    // starts at, so `viewport_width/height` are the logical client area and `resolution_dpi` the
    // DPI scale. Both must be in place BEFORE the first cascade: they are resolved there, once per
    // generation.
    appearance = config.appearance;
    media_context = window_media_context(config.width, config.height, config.dpi_scale, appearance);
    // A caller that set `reduced_motion` explicitly keeps it; otherwise the OS flag is the answer.
    // Keeping one source of truth avoids a host whose animations and media queries disagree.
    if (config.reduced_motion) {
        appearance.reduced_motion = true;
    }
    reduced_motion = appearance.reduced_motion;
    media_context.prefers_reduced_motion = reduced_motion;
    // The window root is the host's geometry: logical size plus the column flex container every
    // app content area starts from. Inline style is the outermost origin, so an app stylesheet
    // can style the root's background but never resize the window.
    apply_root_size();
    // A project without a theme asset still has the built-in `default` theme, so the reserved
    // chrome pair and `var(--token)` behave the same with and without an asset.
    theme_asset = ui::style::default_theme_asset();
    active_theme_id = theme_asset.start;
    rebuild_cascade();
    tree = std::make_unique<ui::style::SceneStyleTree>(root);
    tree->set_viewport(this->config.width, this->config.height);
    provider = std::make_unique<ui::paint::SceneStyleProvider>(this->sheet, *tree);
    provider_view = provider.get();
    pipeline = std::make_unique<ui::frame::FramePipeline>(animations, this->loop, tracker, *damage,
                                                          dirty, this->config.pipeline);
    pipeline->set_stage_clock(loop.stage_clock()); // P1 stage brackets read the loop's clock
    pipeline->set_trace_recorder(config.trace);
    // `@keyframes` for the animation half of the style bridge. The pipeline borrows the vector, so
    // the pointer is refreshed after every rebuild_cascade() that replaces `sheet` (issue #271).
    pipeline->set_style_keyframes(&this->sheet.keyframes());
    animations.set_property_registrations(&this->sheet.property_registrations());
    // Publish the full-quality decision before the first frame, so diagnostics and
    // adaptive_quality() agree from the start instead of reporting a default 1.0 scale for a window
    // configured at another renderScale.
    quality.publish();
    // The ADR-041 settle loop (issue #693): its hooks and round budget live in host_settle.cpp.
    init_settle();
    // The size class the first frame starts at (issue #692): a component that reads
    // `useBreakpoint()` renders the class the window actually has, not the field's initial value.
    pushed_size_class = ui::responsive::size_class_for(media_context);
    pushed_reduced_motion = media_context.prefers_reduced_motion;
    // A host that has never painted anything owes a full-target frame, whatever the tree's dirty
    // flags say. The damage plan is derived from dirty nodes (`FramePipeline::tick` clears the
    // accumulator, then `should_render` comes from the resulting scissors), so a host built around
    // an ALREADY SETTLED tree plans nothing and paints nothing.
    //
    // That is not hypothetical: it is the Android fold defect. Destroying and recreating the
    // surface rebuilds the host around the shell's live scene, whose nodes are already laid out and
    // clean, so the first tick produced an empty plan and the window stayed black until a tap
    // dirtied a node. App launch hid it because a fresh scene is dirty once. Latching here makes
    // the invariant explicit instead of leaving every caller to remember it.
    //
    // `request_full_repaint()` is the public half of these two lines; it is not called because this
    // constructor runs before the `AppHost` that owns it exists.
    full_repaint_pending = true;
    this->loop.mark_render_dirty();
}

void AppHost::Impl::apply_root_size() {
    // Window geometry is host-owned, but the root's layout mode is not: a shell with a sidebar
    // sets its own `display`/`flex-direction` before the host exists, and clobbering it would
    // silently stack the shell. Only fill in the defaults the caller did not choose.
    //
    // The root's geometry is typed (ADR-085 slices 7a/7c): no authored value text, no host-owned
    // buffers and no canonical text stored on the node, so a resize allocates nothing here.
    root.set_inline_style(ui::style::PropertyId::Width, ui::style::ComputedValue::px(config.width));
    root.set_inline_style(ui::style::PropertyId::Height,
                          ui::style::ComputedValue::px(config.height));
    if (!has_inline_style(root, "display")) {
        root.set_inline_style(ui::style::PropertyId::Display, std::string_view("flex"));
    }
    if (!has_inline_style(root, "flex-direction")) {
        root.set_inline_style(ui::style::PropertyId::FlexDirection, std::string_view("column"));
    }
    // The memoised root style (and what inherits from it) is stale until the next full restyle.
    style_tree_populated = false;
}

// One cascade: the constructor sheet (lowest source order), the embedded sheets in table order,
// and the active theme's generated `:root` rule last with `Origin::Theme` (stylesheet-v1.md
// section 9.1). The theme rule cannot win an author declaration of the same token because the
// theme origin ranks below author, and only the active theme is present.
//
// Every sheet is resolved against `media_context` (issue #187): `@media (prefers-color-scheme)`,
// `(prefers-reduced-motion)` and - since issue #436 - the viewport itself are evaluated here, once
// per cascade generation, not per frame. So an appearance change, a theme switch and a resize that
// crosses a breakpoint all go through this one rebuild.
void AppHost::Impl::rebuild_cascade() {
    // One generation per resolved cascade; `AppHost::cascade_generation()` is how a test tells a
    // re-resolve from a layout pass (issue #436).
    ++cascade_generation;
    // The re-resolvable form (issue #187, ADR-048 decision 2): the prepared sheet is media
    // independent, so re-resolving the SAME data against a new `MediaContext` is how a color-scheme
    // change is applied. `base_sheet` is the compiled copy that this then replaces.
    if (base_prepared) {
        ui::style::CompiledStyleSheet combined(*base_prepared, base_origin, {}, media_context);
        // The user-agent defaults ride in every cascade; their origin ranks below all others, so
        // the position here does not matter and an author declaration always wins.
        combined.append_sheet(ui::style::ua_prepared_stylesheet(), ui::style::Origin::UserAgent);
        for (const ui::style::PreparedStyleSheet& prepared : embedded_sheets) {
            combined.append_sheet(prepared);
        }
        combined.append_sheet(ui::style::prepare_theme_stylesheet(theme_asset, active_theme_id),
                              ui::style::Origin::Theme);
        combined.set_environment(style_environment);
        sheet = std::move(combined);
        return;
    }
    ui::style::CompiledStyleSheet combined = base_sheet;
    combined.append_sheet(ui::style::ua_prepared_stylesheet(), ui::style::Origin::UserAgent);
    for (const ui::style::PreparedStyleSheet& prepared : embedded_sheets) {
        combined.append_sheet(prepared);
    }
    combined.append_sheet(ui::style::prepare_theme_stylesheet(theme_asset, active_theme_id),
                          ui::style::Origin::Theme);
    combined.set_environment(style_environment);
    sheet = std::move(combined);
}

// A theme or sheet generation change: every node can resolve different tokens through inheritance,
// so the whole subtree is marked and the style tree and paint cache are rebuilt. The caller
// chooses whether layout is marked: a stylesheet can change any property, while a theme switch
// only changes tokens (a token used by a layout property still re-resolves because begin_frame()
// runs the layout pass whenever style work is due).
void AppHost::Impl::apply_style_generation(ui::Dirty dirty_mask) {
    rebuild_cascade();
    pipeline->set_style_keyframes(&this->sheet.keyframes());
    animations.set_property_registrations(&this->sheet.property_registrations());
    rebuild_style_tree();
    pipeline->invalidate_paint_cache();
    detail::mark_subtree(root, dirty_mask);
    loop.mark_render_dirty();
}

// The window minus every inset an overlay must keep clear of: bars, cutout, keyboard, gesture
// zones and hinge (safe-area-v1.md). Before the first metrics arrive the whole window is usable.
rendering::rhi::Rect AppHost::Impl::overlay_viewport() const {
    rendering::rhi::Rect viewport{0.0f, 0.0f, config.width, config.height};
    if (!safe_area.has_metrics()) {
        return viewport;
    }
    hal::SafeAreaConfig keep_clear;
    keep_clear.sources = hal::kSourcesDefault | hal::kSourceGestures;
    const hal::WindowInsets insets = safe_area.resolve(keep_clear);
    viewport.x = insets.left;
    viewport.y = insets.top;
    viewport.width = std::max(0.0f, config.width - insets.left - insets.right);
    viewport.height = std::max(0.0f, config.height - insets.top - insets.bottom);
    return viewport;
}

bool AppHost::Impl::root_is_rtl() const {
    const auto direction = provider->compute(root).find("direction");
    return direction != nullptr && *direction == "rtl";
}

AppHost::AppHost(ui::Node& root, ui::style::CompiledStyleSheet sheet, runtime::RuntimeLoop& loop,
                 HostConfig config)
    : impl_(nullptr) {
    // Validate before the implementation builds anything from the size.
    config.width = checked_extent(config.width, "width");
    config.height = checked_extent(config.height, "height");
    config.dpi_scale = checked_scale(config.dpi_scale);
    impl_ = std::make_unique<Impl>(root, std::move(sheet), loop, config);
    impl_->reduced_motion = config.reduced_motion;
    impl_->animations.set_reduced_motion(impl_->reduced_motion);
}

// The re-resolvable constructor (issue #187): the prepared sheet is kept so a later color-scheme
// change re-resolves the same data against the new media context instead of re-parsing CSS.
AppHost::AppHost(ui::Node& root, const ui::style::PreparedStyleSheet& laid_out_sheet,
                 runtime::RuntimeLoop& loop, HostConfig config, ui::style::Origin origin)
    : impl_(nullptr) {
    config.width = checked_extent(config.width, "width");
    config.height = checked_extent(config.height, "height");
    config.dpi_scale = checked_scale(config.dpi_scale);
    // Resolve the prepared data once with the startup appearance AND the startup window (issue
    // #436: a host that starts at 390x844 must resolve `@media (max-width: 600px)` on its first
    // cascade, not when it is first resized), then keep the prepared data for every rebuild.
    ui::style::CompiledStyleSheet resolved(laid_out_sheet, origin, {},
                                           window_media_context(config.width, config.height,
                                                                config.dpi_scale,
                                                                startup_appearance(config)));
    impl_ = std::make_unique<Impl>(root, std::move(resolved), loop, config);
    impl_->base_prepared = laid_out_sheet;
    impl_->base_origin = origin;
    impl_->reduced_motion = config.reduced_motion || config.appearance.reduced_motion;
    impl_->animations.set_reduced_motion(impl_->reduced_motion);
}

AppHost::~AppHost() {
    // The root outlives the host (capture_frame reuses one scene across hosts), and the host owns
    // the window geometry: take its width and height declarations back before the host dies.
    if (impl_) {
        impl_->bind_environment(*this, nullptr); // the scheduler's set may outlive this host
        impl_->root.remove_inline_style("width");
        impl_->root.remove_inline_style("height");
        // The selection bridge borrows this host's styles and clipboard: destroy its state
        // before either member dies with `impl_`. The router that holds a copy of the bridge is
        // owned by the same driver that owns this host and is gone by now in every shipped
        // configuration; clearing the stored copy at least leaves no usable dangling hooks.
        if (impl_->selection_bridge.user != nullptr) {
            ui::destroy_static_selection_bridge(impl_->selection_bridge);
        }
    }
}

HostFrame AppHost::begin_frame(double dt, double alpha) {
    Impl& state = *impl_;
    HostFrame frame;
    const diagnostics::TraceSpan frame_trace(state.config.trace, "frame",
                                             diagnostics::TraceCategory::Frame,
                                             state.frame_diagnostics.frames() + 1, 0);
    // Production stage bracket (Phase 1): the style/layout split below, on the loop's clock.
    const ui::frame::FrameStageTimer frame_timer(state.loop.stage_clock());
    // A new frame clears any render-driver stages a previous failed attempt stamped; the window
    // driver sets this frame's pair through observe_render_stages() before end_frame().
    state.last_record_ms = 0.0;
    state.last_submit_ms = 0.0;
    state.enter_frame_boundary();
    // Insets ease before the tick so the layout of this frame already sees the new values; an
    // animation in flight keeps the loop awake, a settled one costs nothing.
    if (state.safe_area.step(dt, state.reduced_motion)) {
        mark_safe_area_nodes(state.root);
    }
    if (state.safe_area.animating()) {
        state.loop.mark_render_dirty();
    }
    // Drag-select autoscroll (issue #1326 tail) steps before the scroll machinery so its offset
    // lands in this frame's dirt. It is its own wake: a held pointer produces no input events, so
    // a moving autoscroll must request the next frame itself.
    if (ui::step_static_selection_autoscroll(state.selection_bridge, state.root, dt)) {
        state.loop.request_frame();
    }
    // Smoothed scroll moves and the scrollbar timeline step before the tick, so the offset change
    // is collected as this frame's Paint|Render dirt.
    state.step_scroll(dt);
    state.begin_view_transition_phase(dt);
    frame.tick = state.pipeline->tick(state.root, dt, alpha);

    // The repaint latches (a full repaint, the carried damage of an unpainted frame) are applied
    // after the tick: tick() starts from a cleared damage accumulator, so latching before it would
    // be dropped. finish_frame() below turns them into the plan.
    state.apply_repaint_latches();

    // Any style or layout work may have changed the tree's shape (a state change can attach a
    // conditional child), and the damage pass latches a full redraw on overflow. Rebuild the
    // selector tree and re-run layout for both; a paint-only frame skips all of it. ADR-041 steps
    // 4a/4b (issue #693) follow every pass: publish the committed layout and run the bounded settle
    // loop, so a container query or an `onSizeChange` callback that changes layout lands in THIS
    // frame instead of the next one.
    const auto restyle_and_layout = [&state, &frame] {
        state.restyle_and_layout(frame.tick, frame.sync, frame.style_rebuilt);
        frame.layout = state.last_applied;
        state.settle_layout();
    };
    const bool geometry_work = frame.tick.needs_style || frame.tick.needs_layout;
    // The style half ends where layout begins (tick, latches, restyle); the pass, settle rounds
    // and damage derivation after it are layout cost.
    state.last_style_ms = frame_timer.elapsed_ms();
    state.layout_frame_with_motion(frame, geometry_work, dt);
    // The canvas colour comes from the app's root view, but it is painted over the whole window:
    // when it changes, the damage of the one dirty node does not cover the rest.
    if (geometry_work && state.provider != nullptr) {
        const std::optional<rendering::rhi::Color> canvas =
            ui::paint::canvas_background(state.root, *state.provider);
        const auto same = [](const std::optional<rendering::rhi::Color>& lhs,
                             const std::optional<rendering::rhi::Color>& rhs) {
            return lhs.has_value() == rhs.has_value() &&
                   (!lhs ||
                    (lhs->r == rhs->r && lhs->g == rhs->g && lhs->b == rhs->b && lhs->a == rhs->a));
        };
        const std::uint64_t image = ui::paint::canvas_image_key(state.root, *state.provider);
        if (!same(canvas, state.canvas_color) || image != state.canvas_image_key) {
            state.canvas_color = canvas;
            state.canvas_image_key = image;
            state.damage->force_full_redraw();
        }
    }
    // Placed overlays need the content size and the anchor bounds, so they position after layout;
    // only a content box that actually moved costs a second pass.
    if (state.overlay_host && state.overlay_host->apply_focus()) {
        state.loop.mark_render_dirty(); // the focus ring repaints
    }
    if (state.overlay_host && state.overlay_host->has_placed()) {
        const auto placed =
            state.overlay_host->place(state.overlay_viewport(), state.root_is_rtl());
        if (placed.closed) {
            state.loop.mark_render_dirty(); // the closing entry unmounts on the next frame
        }
        if (placed.moved) {
            restyle_and_layout();
        }
    }
    state.reveal_focused_text_field();

    if ((geometry_work || state.motion_round_ran || state.observations_served) &&
        state.post_layout_hook.first != nullptr) {
        state.post_layout_hook.first(state.post_layout_hook.second);
    }
    state.commit_view_transition_phase();

    frame.render = state.pipeline->finish_frame(state.root);
    frame.frame_due = state.pipeline->frame_due();
    state.last_render = frame.render;
    // Closes after finish_frame, so the damage derivation is inside the layout half.
    state.last_layout_ms = frame_timer.elapsed_ms() - state.last_style_ms;
    if (!(state.last_layout_ms > 0.0)) {
        state.last_layout_ms = 0.0; // never a negative stage
    }
    return frame;
}

void AppHost::end_frame() { // paint() lives in host_paint.cpp; the record in host_diagnostics.cpp
    impl_->record_frame_diagnostics();
    impl_->note_frame_end();
    impl_->dirty.clear(impl_->root, ui::Dirty::All);
}

// The whole size change lives in host_viewport.cpp: the media context is part of it now (issue
// #436), and the rule that separates "re-resolve the cascade" from "re-lay out" is worth reading in
// one place rather than at the bottom of this file.
void AppHost::resize(float width, float height, float dpi_scale) {
    checked_extent(width, "width");
    checked_extent(height, "height");
    checked_scale(dpi_scale);
    impl_->apply_size(width, height, dpi_scale);
}

void AppHost::set_window_metrics(const hal::WindowMetrics& metrics) {
    Impl& state = *impl_;
    state.apply_chrome_metrics(metrics);
    // A snapshot that names a usable extent is a size change too (issue #436), and it goes through
    // the same path `resize()` does: the media context is the window, so a driver that only feeds
    // metrics must not leave `@media` resolved against the previous rectangle. A snapshot without
    // one (a synthetic event that carries insets only) is not a zero-sized window, so it only moves
    // the safe-area snapshot.
    if (metrics.logical_width >= 1 && metrics.logical_height >= 1 && metrics.dpi_scale > 0.0f) {
        state.apply_size(static_cast<float>(metrics.logical_width),
                         static_cast<float>(metrics.logical_height), metrics.dpi_scale);
    }
    // The fold is part of the media context too (`device-posture`, the viewport-segment features).
    state.apply_fold(metrics.fold);
    state.apply_environment(metrics);
    const bool keyboard_grew = state.safe_area.keyboard_insets_grow(metrics);
    if (!state.safe_area.set_metrics(metrics, state.reduced_motion)) {
        return;
    }
    state.keyboard_reveal_pending_ = state.keyboard_reveal_pending_ || keyboard_grew;
    mark_safe_area_nodes(state.root);
    state.loop.mark_render_dirty();
}

void AppHost::register_embedded_stylesheets(std::span<const ui::style::EmbeddedStylesheet> sheets) {
    impl_->register_embedded_stylesheets(sheets);
}

void AppHost::register_static_stylesheets(std::span<const ui::style::StaticStylesheet> sheets) {
    impl_->register_static_stylesheets(sheets);
}

std::size_t AppHost::rejected_stylesheet_count() const {
    return impl_->rejected_stylesheet_count;
}

void AppHost::set_update_scheduler(ui::UpdateScheduler* scheduler) {
    impl_->scheduler = scheduler;
    impl_->pipeline->set_update_scheduler(scheduler);
    // The settle loop's app callbacks are flushed through the same scheduler, so a component that
    // sets state from `onSizeChange` applies in the round that delivered it (issue #693).
    impl_->settle.set_scheduler(scheduler);
    if (scheduler != nullptr && impl_->reduced_motion) {
        scheduler->set_reduced_motion(true);
    }
    impl_->configure_presence(scheduler);
    impl_->bind_environment(*this, scheduler);
}

bool AppHost::reduced_motion() const {
    return impl_->reduced_motion;
}

// `AppHost::set_appearance` lives in host_appearance.cpp; `AppHost::media_context` in
// host_viewport.cpp; `AppHost::paint_scene` in host_paint.cpp (each at the size budget).

} // namespace tessera::app
