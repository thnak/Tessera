// SPDX-License-Identifier: MIT

#include "host_impl.hpp"
#include "tessera/app/host.hpp"
#include "tessera/hal/safe_area.hpp"
#include "tessera/runtime/frame_time_source.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scrollbar.hpp"
#include "tessera/ui/scene/text_wrap.hpp"
#include "tessera/ui/style/ua_stylesheet.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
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

// Formats `<value>px` into caller-owned storage. The scene borrows inline-style text
// (`Node::set_inline_style` keeps a `string_view`), so the host must own the generated sizes for as
// long as the root carries them. A temporary here leaves the root's computed `width`/`height`
// reading freed memory as soon as the style tree is rebuilt, which makes the layout input - and so
// the layout signature - differ from frame to frame even though nothing was edited.
void write_pixels(std::array<char, 32>& buffer, float value) {
    std::snprintf(buffer.data(), buffer.size(), "%gpx", static_cast<double>(value));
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
        if (declaration.name == name) {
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
    provider = std::make_unique<ui::paint::SceneStyleProvider>(this->sheet, *tree);
    provider_view = provider.get();
    pipeline = std::make_unique<ui::frame::FramePipeline>(animations, this->loop, tracker, *damage,
                                                          dirty, this->config.pipeline);
    // The pipeline's stage brackets read through the loop's clock (Phase 1 production timers): the
    // same instant source the fixed-step loop ticks against, so a ManualClock host records
    // written-zero durations and a SteadyClock window records real ones.
    pipeline->set_stage_clock(loop.stage_clock());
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
    // The size strings live in host-owned buffers because the scene borrows them (see
    // write_pixels); they are stable for the host's lifetime, so a resize re-formats in place
    // and refreshes the declarations without invalidating anything already stored.
    write_pixels(root_width_text_, config.width);
    write_pixels(root_height_text_, config.height);
    root.set_inline_style("width", std::string_view(root_width_text_.data()));
    root.set_inline_style("height", std::string_view(root_height_text_.data()));
    if (!has_inline_style(root, "display")) {
        root.set_inline_style("display", "flex");
    }
    if (!has_inline_style(root, "flex-direction")) {
        root.set_inline_style("flex-direction", "column");
    }
    // The size text is rewritten in place, so the scene sees no edit and marks nothing Style-dirty:
    // the memoised root style (and what inherits from it) is stale until the next full restyle.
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
    // The root outlives the host (capture_frame reuses one scene across hosts) but its width and
    // height declarations borrow this host's buffers: take them back before they die.
    if (impl_) {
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
    // Production stage brackets (Phase 1): the style/layout halves of this frame, timed on the
    // loop's clock so a ManualClock writes exact zeros. The bracket spans the whole frame body;
    // the split at the layout pass (below) attributes the restyle to style and the geometry work
    // to layout, and the exposed `damage_ms` from finish_frame composes inside the layout half.
    const ui::frame::FrameStageTimer frame_timer(state.loop.stage_clock());
    // Overlay opens and closes land on the frame boundary, before anything reads the tree.
    if (state.overlay_host) {
        state.overlay_host->flush();
    }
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
    // The style half ends where layout begins: everything before this point (tick, repaint
    // latches, the selector-tree rebuild and restyle inside `layout_frame`'s own rounds) is
    // cascade/style-sync cost; the pass, the settle rounds and the damage derivation after it
    // are layout cost. A frame with no geometry work still splits, and its layout half is the
    // damage derivation alone.
    state.last_style_ms = frame_timer.elapsed_ms();
    state.layout_frame(frame, geometry_work);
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
        if (!same(canvas, state.canvas_color)) {
            state.canvas_color = canvas;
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

    if (geometry_work && state.post_layout_hook.first != nullptr) {
        state.post_layout_hook.first(state.post_layout_hook.second);
    }

    frame.render = state.pipeline->finish_frame(state.root);
    frame.frame_due = state.pipeline->frame_due();
    state.last_render = frame.render;
    // The layout bracket closes after finish_frame, so the damage derivation it just timed is
    // inside the layout half (style + layout + damage compose to at most the frame total).
    state.last_layout_ms = frame_timer.elapsed_ms() - state.last_style_ms;
    if (!(state.last_layout_ms > 0.0)) {
        state.last_layout_ms = 0.0; // a non-monotonic pair reports 0, never a negative stage
    }
    return frame;
}

ui::frame::FramePaint AppHost::paint(ui::paint::PaintSink& sink, bool force) {
    Impl& state = *impl_;
    const rendering::RedrawPlan& plan = state.last_render.redraw_plan;
    ui::frame::FramePaint painted;
    if (force && !plan.full_redraw && plan.scissors.empty()) {
        // A forced paint with no plan (first exposure, post-recovery) must still cover the window;
        // the plan-driven overload would return without painting because it has no regions.
        painted = state.pipeline->paint_frame(state.root, *state.provider, sink, true);
    } else {
        painted = state.pipeline->paint_frame(state.root, *state.provider, sink, plan, force);
    }
    // The paint half of the recorded sample (Phase 1), from the pipeline's own bracket.
    state.last_paint_ms = painted.paint_ms;
    return painted;
}

void AppHost::Impl::record_frame_diagnostics() {
    // One sample per completed frame (Phase 1): the begin_frame halves, the paint half stamped by
    // paint()/paint_scene(), and the fields the render decision already carries. `frame_ms` here
    // is the in-host CPU cost through the paint; the window driver separately feeds its
    // through-present cost to the adaptive controller and the budget recorder, so the two are
    // deliberately close but not identical. Allocations stay 0 here (see the hook below): only a
    // binary that opts into the counting operator new reports them, via set_allocation_counter.
    runtime::FrameDiagnosticsSample sample;
    sample.steps = 1;
    sample.damage_rects = last_render.damage.rects;
    sample.redraw_scissors = last_render.redraw_plan.scissors.size();
    sample.full_redraw = last_render.full_redraw;
    sample.glass_backdrop_count = 0;
    sample.style_ms = last_style_ms;
    sample.layout_ms = last_layout_ms;
    sample.paint_ms = last_paint_ms;
    sample.frame_ms = last_style_ms + last_layout_ms + last_paint_ms;
    sample.dependency_walk_visits = 0;
    if (allocation_counter_) {
        const std::size_t allocations = allocation_counter_(allocation_counter_user_);
        sample.allocations =
            allocations >= allocations_reported_ ? allocations - allocations_reported_ : 0;
        allocations_reported_ = allocations;
    }
    frame_diagnostics.record(sample);
    last_paint_ms = 0.0;
}

void AppHost::end_frame() {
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
    if (!state.safe_area.set_metrics(metrics, state.reduced_motion)) {
        return;
    }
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
}

bool AppHost::reduced_motion() const {
    return impl_->reduced_motion;
}

// `AppHost::set_appearance` (issue #187) lives in host_appearance.cpp: the rule it encodes - which
// appearance changes force a cascade re-resolve - is worth stating in one place, and host.cpp is at
// its size budget.

// `AppHost::media_context` lives in host_viewport.cpp, beside the one writer of the snapshot.

// `AppHost::paint_scene` lives in host_paint.cpp: building the one PaintContext it paints with
// is worth stating in one place, and host.cpp is at its size budget.

} // namespace tessera::app
