// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

// The `runtime` object of `tessera.json`: the C++ model and its loader
// (docs/specs/runtime-config-v1.md sections 3, 4 and 6).
//
// Section 6 declares the mirror in namespace `tessera` rather than `tessera::runtime`, so a project
// config is named `tessera::RuntimeConfig` exactly as the spec shows.
namespace tessera {

enum class VsyncMode : std::uint8_t { Off, On, Adaptive, Mailbox };
enum class RefreshMode : std::uint8_t { Off, Auto, Preferred };
enum class FramePacing : std::uint8_t { Auto, Smooth, LowLatency, PowerSave };
enum class DirtyMode : std::uint8_t { Auto, On, Off };
enum class PowerPolicy : std::uint8_t { Adaptive, PowerSave, Balanced, Performance, Benchmark };
enum class ResizeMode : std::uint8_t { Live, Deferred, Adaptive };
// ADR-083 frame target: Off paints into the swapchain image as before; Hybrid paints partial frames
// into the frame target and full redraws directly into the image; Always sends every direct frame
// through the frame target (the equivalence and measurement mode).
enum class FrameTargetMode : std::uint8_t { Off, Hybrid, Always };

struct RuntimeConfig {
    double fixed_timestep_hz = 60.0;
    std::uint32_t max_fps = 0;
    VsyncMode vsync = VsyncMode::On;
    RefreshMode dynamic_refresh_rate = RefreshMode::Auto;
    std::uint32_t preferred_refresh_rate = 0;
    FramePacing frame_pacing = FramePacing::Auto;
    std::uint32_t latency_frames = 2;
    bool allow_tearing = false;
    double max_frame_delta_ms = 250.0;
    std::uint32_t max_updates_per_frame = 5;
    float render_scale = 1.0f;
    bool render_on_demand = true;
    PowerPolicy power_policy = PowerPolicy::Adaptive;
    bool adaptive_quality = true;
    float min_render_scale = 0.6f;
    double frame_budget_ms = 0.0;
    bool pause_when_occluded = true;
    bool pause_when_unfocused = false;
    std::uint32_t background_max_fps = 0;
    ResizeMode resize_mode = ResizeMode::Adaptive;
    double resize_debounce_ms = 16.0;
    double swapchain_recreate_delay_ms = 16.0;
    std::uint32_t max_pending_resizes = 1;
    std::uint32_t layout_observation_max_rounds = 4;
    std::uint32_t async_worker_threads = 0;
    std::uint32_t async_io_threads = 1;
    std::uint32_t async_queue_capacity = 4096;
    double async_main_thread_budget_ms = 2.0;
    bool async_trace_tasks = false;
    DirtyMode dirty_rendering = DirtyMode::Auto;
    bool damage_rects = true;
    std::uint32_t max_damage_rects = 16;
    float full_redraw_threshold = 0.6f;
    std::uint32_t layer_cache_budget_mb = 64;
    std::uint32_t draw_list_cache_budget_mb = 32;
    std::uint32_t view_transition_max_mb = 64;
    std::uint32_t gpu_frames_in_flight = 2;
    bool animation_interpolation = true;
    float interpolation_epsilon_px = 0.0625f;
    bool deterministic = false;
    // Glass (docs/specs/glass-v1.md sections 5 and 8). These bound the cost of `backdrop-filter`
    // without ever turning the effect off: the blur radius clamp in CSS pixels, the bounded pool of
    // blur targets per frame, and the backdrop area above which a region is blurred at half
    // resolution (device pixels; 4 Mpx = 4,000,000). Last in the struct so positional aggregate
    // initialization of the older fields keeps its meaning.
    float glass_max_blur_radius = 64.0f;
    std::uint32_t glass_max_blur_targets = 4;
    std::uint32_t glass_max_backdrop_area = 4'000'000;
    // CPU culling (docs/specs/runtime-config-v1.md section 6.2, issue #474): the renderer drops a
    // quad whose transformed bounds cannot touch the active scissor or the damage bounding box.
    // `false` stages every quad as before, so the two can be compared when debugging; the pixels
    // are identical either way. Last in the struct, like the glass fields, so positional aggregate
    // initialization of the older fields keeps its meaning.
    bool cull_draws = true;
    // Offscreen layer pool memory (offscreen-layers.md section 5e): the byte cap on all pooled
    // targets together, in MiB, and the seconds a lone settled window waits before releasing the
    // pool. Both are read when the window is created (no live reload). Last in the struct so
    // positional aggregate initialization of older fields keeps its meaning.
    std::uint32_t offscreen_max_mb = 256;
    double offscreen_idle_seconds = 2.0;
    // Generic layer promotion (issue #1014, offscreen-layers-retention.md section 11): a clean,
    // big, expensive container is kept as a retained layer too. Off by default; read where the
    // window builds its pipeline config. Last in the struct so positional aggregate initialization
    // of the older fields keeps its meaning.
    bool layer_promotion = false;
    // Draws the diagnostics overlay (fps, frame ms, damage, layer cache) over the window after the
    // scene (issue #1024). Off by default; a hot-path cost only while on. Last in the struct.
    bool diagnostics_overlay = false;
    // ADR-083 persistent frame target: frames that would paint into the swapchain image paint into
    // one window-owned target and are copied into the image (see FrameTargetMode). Hybrid by
    // default: only frames with a partial plan go through it. Off paints every frame straight into
    // the image, the switch for tracing the direct path. Last in the struct.
    FrameTargetMode frame_target = FrameTargetMode::Hybrid;
    // Element-transitions-v1 section 3.6 and 10 (ADR-139): the exit lifetime cap and the exiting
    // count per presence. Last in the struct so positional aggregate initialization of the older
    // fields keeps its meaning.
    std::uint32_t presence_exit_timeout_ms = 1000;
    std::uint32_t presence_max_exiting = 32;
    // Section 3.7 and 10: the laid-out node budget per tick of `layout-animation: size`; 0 turns
    // size animation off.
    std::uint32_t layout_animation_max_nodes = 64;
    // Element-transitions-v1 section 9 and 10 (ADR-139): shared elements (named groups) per view
    // transition; 0 disables sharing. Last in the struct so positional aggregate initialization of
    // the older fields keeps its meaning.
    std::uint32_t view_transition_max_shared_elements = 8;

    [[nodiscard]] bool operator==(const RuntimeConfig&) const = default;
};

// One failure class per kind of rejection. `MalformedJson` is a document-level syntax error (its
// `field` is empty); every other code names the runtime object's JSON key it rejected.
enum class RuntimeConfigErrorCode : std::uint8_t {
    MalformedJson, // not JSON, duplicate key, invalid UTF-8, bad escape, nesting too deep
    InvalidType,   // member has the wrong JSON type (integer vs number is part of the field table)
    InvalidValue,  // an enum string is not one of the documented values
    OutOfRange,    // outside the documented range of a field the table does not clamp
    NonFinite,     // NaN/+-inf, including a literal that overflows double
    CrossField,    // minRenderScale > renderScale
    UnknownField,  // a key that is not a runtime-config field (section 4 rule 11: strict schema)
};

[[nodiscard]] std::string_view to_string(RuntimeConfigErrorCode code) noexcept;

struct RuntimeConfigError {
    RuntimeConfigErrorCode code = RuntimeConfigErrorCode::MalformedJson;
    // JSON key of the rejected member; empty when the document itself is the problem.
    std::string field;
    // Human-readable explanation. Names `field` and, for `InvalidValue`, the allowed set; for
    // `CrossField`, both fields.
    std::string message;
    // Byte offset of the offending value in the input, or of the syntax error; 0 when not
    // applicable (including a missing member).
    std::size_t offset = 0;

    [[nodiscard]] bool operator==(const RuntimeConfigError&) const = default;
};

// Parses a whole `tessera.json` document and validates its optional `runtime` object. A document
// without `runtime` (or with `"runtime": null`) yields the documented defaults; `{}` does too.
//
// Validation follows the section 3 field table: `renderScale` and `layoutObservationMaxRounds`
// clamp to their ranges (the only two the table says clamp); every other range is an error, as is
// a wrong JSON type (an integer field needs an integer literal, not `60.0` or `1e2`), a non-finite
// number, and `minRenderScale > renderScale` after clamping. A key that is not a runtime-config
// field is an `UnknownField` error (section 4 rule 11), naming the first unknown key in document
// order.
//
// Deterministic: the same input always produces an identical struct, the same input and the same
// first error, no clock/RNG/locale is consulted, and the returned `RuntimeConfig` owns no
// allocation.
[[nodiscard]] std::expected<RuntimeConfig, RuntimeConfigError>
parse_runtime_config(std::string_view project_json);

} // namespace tessera
