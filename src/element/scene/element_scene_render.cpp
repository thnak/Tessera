// SPDX-License-Identifier: MIT
//
// Offscreen rendering for the scene bridge (issue #1432 slice 5, spec sections 6-7, 12):
// `render_tick` drives every entry's `ElementHost::render` on the bridge's own command list
// (own pass → element `on_render` → `copy_target_to_buffer` → sync submit → CPU readback →
// upload `Texture::write` for the composite), and `paint_node_content` composites exactly one
// `TextureDraw` (or the deterministic magenta/black fallback). See element_scene_host.hpp for
// the tick contract and the in-`on_render` reentrancy rule.
//
// Threading facts, as they are: the paint pass is synchronous on the calling thread, and
// `render_tick` is called by the app on that same thread before paint (the
// `ChartSurfaceHost::tick(dt, device)` slot). So `on_render` inherits the UI thread here;
// the "render thread" of spec §5.1 is the offscreen-pass recording discipline, not a separate
// OS thread: the element records GPU commands only and must not mutate UI state (the bridge
// refuses `update`/`resize`/`detach` from inside `on_render` with
// `TESSERA_ELEMENT_RENDER_REENTRANT`, counted, never disabling). No blocking waits beyond
// the seam's own synchronous `submit()` ("for offscreen rendering, readback and tests only").
//
// Retirement: a replaced target is destroyed only after its own `submit()` completed on this
// thread (the seam guarantees the GPU finished), so no frame in flight can read it — the
// retirement queue of spec §9 is that guarantee, inline. Device loss (`DeviceStatus::Lost`)
// drops the entry's state; the next tick recreates it (the canvas null→recreate discipline).

#include "tessera/diagnostics/trace.hpp"
#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/device_status.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/paint/texture_draw.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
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

constexpr std::uint32_t kMaxRenderDimension = 4096;

// The pixel extent of a node box for rendering (spec §7.1: logical bounds × scale, capped by
// `maxPixelSize`). Mirrors the bridge's own resize sizing, so render and resize agree at
// scale != 1. Hostile/oversize geometry is clamped, counted, and stretched at composite —
// never refused, since the layout already placed the box. Non-finite/negative → zero.
rendering::rhi::Extent2D clamped_render_extent(const ui::Node& node,
                                               const ElementManifest& manifest, float scale,
                                               bool& clamped) {
    const auto sane = [](float value) noexcept -> float {
        return std::isfinite(value) && value > 0.0f ? value : 0.0f;
    };
    const float factor = std::isfinite(scale) && scale > 0.0f ? scale : 1.0f;
    const auto to_pixels = [factor, sane](float value) noexcept -> std::uint32_t {
        return static_cast<std::uint32_t>(
            std::ceil(static_cast<double>(sane(value)) * static_cast<double>(factor)));
    };
    const std::uint32_t logical_w = to_pixels(node.bounds().width);
    const std::uint32_t logical_h = to_pixels(node.bounds().height);
    const std::uint32_t cap_w =
        manifest.max_pixel_width != 0 ? manifest.max_pixel_width : kMaxRenderDimension;
    const std::uint32_t cap_h =
        manifest.max_pixel_height != 0 ? manifest.max_pixel_height : kMaxRenderDimension;
    const std::uint32_t width = std::min(logical_w, cap_w);
    const std::uint32_t height = std::min(logical_h, cap_h);
    clamped = (width != logical_w) || (height != logical_h);
    return {width, height};
}

// The deterministic fallback (spec §12, slice-5 choice): a 2x2 magenta/black checker at the
// border box via `fill_rect` (existing sink op, no new PaintOp). Magenta = missing-texture
// convention; the pattern (not a flat fill) survives color-blind inspection and screenshots
// identically on every backend, CPU or lavapipe.
void paint_fallback(ui::paint::PaintSink& sink, const rendering::rhi::Rect& box) {
    const rendering::rhi::Color magenta{1.0f, 0.0f, 1.0f, 1.0f};
    const rendering::rhi::Color black{0.0f, 0.0f, 0.0f, 1.0f};
    const float half_w = box.width * 0.5f;
    const float half_h = box.height * 0.5f;
    sink.fill_rect({box.x, box.y, half_w, half_h}, magenta);
    sink.fill_rect({box.x + half_w, box.y, box.width - half_w, half_h}, black);
    sink.fill_rect({box.x, box.y + half_h, half_w, box.height - half_h}, black);
    sink.fill_rect({box.x + half_w, box.y + half_h, box.width - half_w, box.height - half_h},
                   magenta);
}

} // namespace

void ElementSceneHost::drop_render_state(Entry& entry) noexcept {
    entry.render_target.reset();
    entry.readback.reset();
    entry.upload_texture.reset();
    entry.pixels.clear();
    entry.pixels.shrink_to_fit();
    entry.rendered_pixels = {};
    entry.has_composite = false;
    entry.needs_render = true;
}

bool ElementSceneHost::refuse_if_rendering(Entry& entry, std::string_view operation,
                                           ui::boundary::Error& error) const {
    if (entry.host == nullptr || !entry.host->in_render()) {
        return false;
    }
    ++entry.reentrants;
    error.code = std::string(kRenderReentrantCode);
    error.message = std::string(operation) +
                    ": called from inside `on_render` (no UI mutation while "
                    "recording; use the context's `request_render()` instead)";
    error.kind = ui::boundary::ErrorClass::Recoverable;
    return true;
}

void ElementSceneHost::render_tick(rendering::rhi::Device& device) {
    for (Entry& entry : entries_) {
        if (entry.node == nullptr || entry.host == nullptr) {
            continue;
        }
        if (!entry.node->rendered()) {
            continue; // hidden: skip render (continuous stops here too); keep the target
        }
        if (entry.host->is_disabled()) {
            continue; // disabled: the fallback paints; never re-render a broken element
        }
        const bool continuous = entry.host->manifest() != nullptr &&
                                entry.host->manifest()->render_mode == RenderMode::Continuous;
        if (!continuous && !entry.needs_render) {
            continue; // onDemand and clean: the last upload texture still composites
        }
        if (!render_entry(entry, device)) {
            // Failed (target, render or device): the element is disabled by the host contract
            // and `has_composite` is already cleared, so this paint falls back. Count it.
            ++entry.fallbacks;
        }
        damage(*entry.node);
    }
}

bool ElementSceneHost::render_entry(Entry& entry, rendering::rhi::Device& device) {
    using namespace rendering::rhi;
    diagnostics::TraceRecorder* recorder =
        entry.host != nullptr ? entry.host->trace_recorder() : nullptr;
    // The span records Begin/End on the borrowed recorder (nothing when null); the counter
    // bumps either way (the slice-4 tracing contract). `[[maybe_unused]]`: the span's only
    // work is its destructor.
    // Built with emplace, not a conditional expression: MSVC 14.52 instantiates the (deleted)
    // optional<TraceSpan> copy constructor for the ternary even though the type is never copied.
    [[maybe_unused]] std::optional<diagnostics::TraceSpan> span;
    if (recorder != nullptr) {
        span.emplace(*recorder, "element.render", diagnostics::TraceCategory::Frame,
                     entry.frame.frame_index, 0);
    }
    ui::perf::bump(ui::perf::Counter::ElementRender);
    if (device.status() == DeviceStatus::Lost) {
        // Canvas discipline: drop everything, re-create on the next tick after recovery.
        drop_render_state(entry);
        return false;
    }
    bool clamped = false;
    const float scale = entry.frame.scale;
    const Extent2D pixels =
        clamped_render_extent(*entry.node, *entry.host->manifest(), scale, clamped);
    if (clamped) {
        ++entry.clamps;
    }
    if (pixels.width == 0 || pixels.height == 0) {
        return true; // zero-size: nothing to render, and nothing failed
    }
    if (entry.render_target == nullptr || entry.rendered_pixels.width != pixels.width ||
        entry.rendered_pixels.height != pixels.height) {
        // (Re)create: lazily, on pixel-extent change, after loss. The old target died with
        // its own submit long ago (`render_tick` is synchronous), so no frame in flight
        // reads it — the spec §9 retirement, inline. The readback and the upload texture
        // follow the same extent.
        RenderTargetDesc desc;
        desc.extent = pixels;
        desc.format = TextureFormat::R8G8B8A8Unorm;
        desc.clear_color = {0.0f, 0.0f, 0.0f, 0.0f};
        desc.load_op = LoadOp::Clear;
        desc.store_op = StoreOp::Store;
        desc.sample_count = 1;
        // Depth follows the element's own pipeline declaration (spec §7.3: depthTest/depthWrite
        // in `pipeline`; "depth if declared"): the target owns a depth attachment exactly when
        // the manifest asks for depth testing or writing. `depthFormat` names the format when
        // present (validated to empty-or-`d32_float`); the JSON manifest reader does not populate
        // the pipeline booleans yet, so either signal alone enables depth (the format gate still
        // applies).
        const bool wants_depth = entry.host->manifest()->pipeline_depth_test ||
                                 entry.host->manifest()->pipeline_depth_write ||
                                 !entry.host->manifest()->depth_format.empty();
        if (wants_depth) {
            desc.depth_attachment = true;
            desc.depth_clear = 1.0f;
        }
        try {
            auto target = device.create_render_target(desc);
            const std::size_t bytes = static_cast<std::size_t>(pixels.width) * pixels.height * 4U;
            auto readback = device.create_buffer({bytes, BufferUsage::Readback});
            TextureDesc texture_desc;
            texture_desc.extent = pixels;
            texture_desc.format = TextureFormat::R8G8B8A8Unorm;
            auto texture = device.create_texture(texture_desc);
            entry.render_target = std::move(target);
            entry.readback = std::move(readback);
            entry.upload_texture = std::move(texture);
            entry.pixels.assign(bytes, 0);
            entry.rendered_pixels = pixels;
        } catch (const std::exception&) {
            drop_render_state(entry);
            return false;
        }
    }
    // Record the offscreen pass on the bridge's own command list. The pass is the element's
    // whole world this tick: clear to transparent, the element's commands, end, copy out.
    std::unique_ptr<CommandList> commands;
    try {
        commands = device.create_command_list();
    } catch (const std::exception&) {
        return false;
    }
    RenderTargetDesc desc;
    desc.extent = pixels;
    desc.format = TextureFormat::R8G8B8A8Unorm;
    desc.clear_color = {0.0f, 0.0f, 0.0f, 0.0f};
    desc.load_op = LoadOp::Clear;
    desc.store_op = StoreOp::Store;
    desc.sample_count = 1;
    if (entry.render_target->has_depth()) {
        desc.depth_attachment = true;
        desc.depth_clear = 1.0f;
    }
    try {
        commands->begin_render_pass(*entry.render_target, desc);
    } catch (const std::exception&) {
        return false;
    }
    CustomElementRenderContext context;
    context.set_commands(commands.get());
    context.set_color_target(entry.render_target.get());
    context.set_depth_target(entry.render_target->has_depth() ? entry.render_target.get()
                                                              : nullptr);
    context.set_viewport(
        Rect{0.0f, 0.0f, static_cast<float>(pixels.width), static_cast<float>(pixels.height)});
    context.set_pixel_size(pixels);
    context.set_frame(entry.frame);
    context.set_request_render([this, node = entry.node] {
        Entry* found = find(*node);
        if (found != nullptr) {
            found->needs_render = true;
        }
    });
    // Consume the flag BEFORE the element runs: a `request_render()` from inside
    // `on_render` arms the NEXT tick, and clearing after the call would clobber it.
    entry.needs_render = false;
    auto rendered = entry.host->render(context);
    if (!rendered) {
        // `Error` return or throw: the host already disabled the element. Fall back.
        entry.has_composite = false;
        return false;
    }
    try {
        commands->end_render_pass();
        // Copy the (1x, resolved) target into the readback buffer, submit synchronously
        // (the seam's offscreen/readback/test path), then upload for the composite.
        commands->copy_target_to_buffer(*entry.render_target, *entry.readback);
        commands->submit();
        entry.readback->read(entry.pixels.data(), entry.pixels.size());
        entry.upload_texture->write(entry.pixels.data(), entry.pixels.size());
    } catch (const std::exception&) {
        entry.has_composite = false;
        entry.needs_render = false;
        return false;
    }
    entry.has_composite = true;
    // No second consume here: the flag was consumed before `on_render` ran, so a self
    // `request_render()` from inside it survives and arms exactly one more tick.
    return true;
}

std::expected<void, ui::boundary::Error> ElementSceneHost::request_render(ui::Node& node) {
    Entry* entry = find(node);
    if (entry == nullptr) {
        return std::unexpected(no_element("request_render"));
    }
    entry->needs_render = true;
    return {};
}

bool ElementSceneHost::has_composite(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr && entry->has_composite && entry->upload_texture != nullptr;
}

std::span<const std::uint8_t>
ElementSceneHost::rendered_pixels(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    if (entry == nullptr || !entry->has_composite) {
        return {};
    }
    return entry->pixels;
}

rendering::rhi::Extent2D ElementSceneHost::rendered_extent(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->rendered_pixels : rendering::rhi::Extent2D{};
}

std::uint64_t ElementSceneHost::render_fallbacks(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->fallbacks : 0;
}

std::uint64_t ElementSceneHost::render_clamps(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->clamps : 0;
}

std::uint64_t ElementSceneHost::render_reentrants(const ui::Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->reentrants : 0;
}

void ElementSceneHost::paint_node_content(const ui::Node& node,
                                          const rendering::rhi::Rect& border_box, float opacity,
                                          ui::paint::PaintSink& sink) const {
    if (border_box.width <= 0.0f || border_box.height <= 0.0f) {
        return;
    }
    const Entry* entry = find(node);
    if (entry == nullptr) {
        return; // plain node: nothing hosted, nothing painted
    }
    if (!node.visible()) {
        return;
    }
    if (!entry->has_composite || entry->upload_texture == nullptr) {
        // No device yet, first paint before any tick, a failed render, or an element
        // disabled with nothing live to show: the deterministic fallback, never stale
        // pixels (render_entry clears `has_composite` on every failure). A disabled
        // element WITH a last good texture keeps compositing it (frozen, honest).
        paint_fallback(sink, border_box);
        return;
    }
    const float alpha = std::clamp(opacity, 0.0f, 1.0f);
    if (alpha <= 0.0f) {
        return;
    }
    // ONE quad over the border box (CanvasHost mode-(b) shape): the box is in sink space,
    // the sink scales to device pixels; uv covers the whole clamped target.
    ui::paint::TextureDraw draw;
    draw.rect = border_box;
    draw.texture = entry->upload_texture.get();
    draw.uv = rendering::rhi::Rect{0.0f, 0.0f, 1.0f, 1.0f};
    draw.tint = rendering::rhi::Color{1.0f, 1.0f, 1.0f, alpha};
    sink.draw_texture(draw);
}

} // namespace tessera::element
