# V1-M1 Core runtime ([milestone 1](https://github.com/thnak/Tessera/milestone/1)) — Big Step B

Part of the [V1 roadmap](README.md). Moved verbatim from `AGENTS.md` on 2026-12-15; the
scheduling rules (farming protocol, priority tracks) stay in [`AGENTS.md`](../../AGENTS.md).

Acceptance: the static dashboard idles with zero presents; goldens green in CI on Windows and Linux.

- [x] **B1:** RHI, null + Vulkan backends, batched 2D, scene graph/events —
      [`docs/images/batched2d.png`](../../docs/images/batched2d.png).
- [x] **B2:** the layout engine (ADR-143 formatting contexts) — `src/ui/layout/context/`, `src/ui/layout/layout_engine.cpp`.
- [x] **B2:** Input: normalized events, focus, pointer capture, pseudo-states —
      `src/ui/scene/input_dispatch.cpp`, `tests/unit/input_hover_tests.cpp`.
- [x] **B2:** Fixed-step loop: accumulator, HAL clock, pacing, deterministic driver —
      `src/runtime/{fixed_step,system_clock,runtime_loop,frame_pacer}.cpp`.
- [x] **B2:** Async: cancellation, executors, completion queue, `Task<T>`, I/O executor —
      `src/runtime/{async,worker_executor,task,io_executor}.cpp`.
- [x] **B2:** Pixel goldens via lavapipe/CPU — `batched2d_golden`, `batched2d_cpu_golden` in
      `tests/gpu/CMakeLists.txt`.
- [x] **B2:** Stylesheet: `var()` substitution with inheritance, fallback and cycle detection —
      `src/ui/style/properties/var_resolve.cpp`, `tests/unit/cascade_tests.cpp`, `tests/unit/style_var_tests.cpp`.
- [x] **B2:** Stylesheet: `text-transform` (`uppercase`/`lowercase`/`capitalize`) — text paint
      test — `src/ui/text/text_transform.cpp`, `tests/unit/text_transform_tests.cpp`.
- [x] **B2:** Stylesheet: `word-spacing` — `src/ui/text/text_wrap.cpp`,
      `tests/unit/word_spacing_tests.cpp`.
- [x] **B2:** Text stack done except ICU in CI: add the `icu-text` job
      (`TESSERA_ICU_REDUCED_DATA=ON`, filtered text ctest) — `.github/workflows/linux.yml`,
      `docs/design/icu-data.md`.
- [x] **B2:** Dirty rendering done except per-node paint caches — clean subtrees are not
      re-recorded; damage equivalence still passes —
      `src/ui/paint/paint_cache.cpp`, `src/ui/frame/frame_pipeline.cpp`,
      `tests/unit/paint_cache_tests.cpp`, `tests/unit/frame_paint_cache_tests.cpp`.
- [x] **B2:** Pacing done except dynamic refresh/VRR — pacer follows a scripted rate change —
      `src/runtime/frame_pacer.cpp`, `tests/unit/frame_pacer_tests.cpp`.
- [x] **B2:** Power: adaptive quality and occluded/background pause — occluded window presents
      nothing (overlaps ADR-050 AF3) — pause landed (`src/app/window_lifecycle.cpp`,
      `tests/gpu/app_window_occluded_tests.cpp`); `pauseWhenOccluded` is wired through
      `WindowOptions::runtime` (`src/app/window_config.cpp`); the adaptive-quality controller
      `src/runtime/adaptive_quality.cpp` reports a clamped render-scale decision with hysteresis
      (`tests/unit/adaptive_quality_tests.cpp`) and the host consumes it
      (`src/ui/scale/render_target_extent.cpp`, `tests/gpu/app_window_render_scale_tests.cpp`):
      a downgrade renders into a smaller target and blits it up, while scale 1.0 keeps the
      direct path and every golden unchanged. Step 3 landed too: a downgrade lowers the present
      cap to the next refresh divisor (`src/runtime/present_cap.cpp`,
      `tests/gpu/app_window_present_cap_tests.cpp`), and its divisor base is a real HAL query
      (`hal::Window::display_refresh_hz()`, `src/hal/window/refresh_rate.cpp`: Win32 monitor
      mode, X11 RandR, unknown elsewhere). Steps 1 and 4 are the ladder's two ends
      ([#147](https://github.com/thnak/Tessera/issues/147), decisions in `performance.md` §6.1):
      position 1 caps blurred box-shadow layers (`PaintContext::reduce_effects`), the last
      position freezes paint-only animations (`AnimationRuntime::set_suspend_non_essential`). The frame-time
      signal comes from GPU timestamps when the device reports usable ones and from the CPU
      otherwise (`include/tessera/rendering/rhi/timestamp.hpp`,
      `tests/unit/gpu_frame_time_tests.cpp`).
- [x] **B2:** Multi-frame sync: timeline semaphores (two frames in flight already work) — smoke
      test validation-clean — `src/rendering/backend/vulkan/src/vulkan_swapchain_present.cpp`,
      `tests/gpu/vulkan_timeline_frame_tests.cpp`.
- [x] **B2:** Interpolation alpha wake threshold + `animationInterpolation` config key —
      `animationInterpolation` is wired through `WindowOptions::runtime`
      (`src/app/window_config.cpp`); the threshold is decided (duplicate-present suppression, never a
      wake source) and implemented for the interpolated box as `interpolation_epsilon_px` (runtime key
      `interpolationEpsilonPx`); suppressing the dirty-driven present itself is tracked in #200, pending a measurement
      ([#148](https://github.com/thnak/Tessera/issues/148)).
- [x] **B2:** Call the shader manifest validator before `glslc` — bad manifest fails the build —
      `tools/shaders/manifest.json`, `tools/shaders/manifest_check.cpp`,
      `src/rendering/backend/vulkan/CMakeLists.txt`,
      `tests/unit/manifest/manifest_build_step_tests.cpp`.
- [x] **B2:** Harness goldens: baselines in `tests/golden/baseline/harness/`, run on lavapipe CI —
      `tests/gpu/harness_frame_capture_tests.cpp`, `tests/golden/baseline/harness/fixture_golden.png`.
- [x] **B2:** Wider CPU goldens (borders, clips, gradients) — bit-exact on every platform —
      `tests/gpu/cpu_wide_golden_tests.cpp`, `tests/golden/baseline/cpu_wide/`.
- [x] **B2:** Host-owned `CaretBlink` in `WindowHost` — toggles under `ManualClock`; idle when
      unfocused — `src/app/window_lifecycle.cpp`, `tests/gpu/app_window_caret_tests.cpp`.
- [x] **B2:** `scrollIntoView` reveals an unrealized virtual item via `VirtualRange` — harness
      script — `src/harness/manifest_virtual.cpp`,
      `include/tessera/automation/virtual_collection.hpp`,
      `tests/unit/harness/scroll_into_view_tests.cpp`.
- [x] **B2:** Compile the POSIX `poll` path of `LineTransport::wait_readable` — real POSIX stdio
      test — `src/harness/stdio_transport.cpp`, `tests/unit/harness/stdio_transport_posix_tests.cpp`.
- [x] #155: **B3:** Wayland window + Vulkan surface (Win32/X11 incl. swapchain retirement and device-loss
      recovery done) — smoke test. A Linux backend selector (`src/platform/linux/window_linux.cpp`,
      pinned by `TESSERA_WINDOW_BACKEND`) picks X11 or Wayland per session, so a box with only one
      dev package still builds; either backend is compiled only when found. Wayland lives in
      `src/platform/linux/window_wayland{,_dispatch,_shell}.{cpp,hpp}` and
      `window_wayland_internal.hpp` (xdg-shell handshake with ping/pong, never draw before
      `ack_configure`, `wl_display` pump at the tick boundary); the code comes from
      `cmake/TesseraWayland.cmake`, which runs `wayland-scanner client-header`/`private-code` at
      configure time as a build artifact (never committed). The Vulkan half is
      `src/rendering/backend/vulkan/src/vulkan_present_platform.cpp` (`PresentPlatform` selection)
      plus the `VK_KHR_wayland_surface` path in `vulkan_swapchain.cpp`, and the RHI carries it as
      `rhi::SurfacePlatform` (`include/tessera/rendering/rhi/{types,swapchain,version}.hpp`, RHI 1.4).
      Evidence: `window_wayland` and `vulkan_swapchain_wayland` (`tests/unit/window_wayland_tests.cpp`,
      `tests/gpu/vulkan/vulkan_swapchain_wayland_tests.cpp`) pass against a real weston 14 headless
      compositor (`window_wayland: ok (320x200 on wayland-tessera)`,
      `vulkan_swapchain_wayland: ok (320x200, presents=1, alpha=premultiplied)`); the X11 suite is
      unchanged on the same build (`window_x11`, `window_x11_input`, `window_x11_real_input`,
      `window_metrics`, `rhi_null`), and X11-only and no-display configures both build. Windows and
      Linux both build warnings-as-errors. Not exercised: a real (non-headless) compositor, fractional
      scaling, and a Wayland session under XWayland (the X11 tests now pin the backend so they cannot
      silently pick Wayland).
- [x] **B3:** Linux input: XInput2 scroll/touch/pen, IME pre-edit (#55) — synthetic pump
      tests — `src/platform/linux/x11_xi2_translation.cpp` (valuator scroll, touch, pen),
      `src/platform/linux/x11_ime_composition.cpp` (pre-edit state machine),
      `tests/unit/x11_input_translation_xi2_tests.cpp`; the pump selects XI2 when present and
      falls back to the unchanged core path. Touch/pen/XIM were exercised only at the
      translation layer and on Xvfb (no touch/pen hardware, no IM server), and nothing paints
      the pre-edit yet because there is no text editor.
- [x] #156: **B3:** OS events (ADR-023, accepted): first slice is the normalized `OsEvent`/`WindowMetrics`/`FoldInfo`
      types, a synthetic event injector, and display-capability events on Windows and X11 (DPI, scale,
      refresh, work area) — synthetic display scripts pass; fold/posture/hinge backends are post-V1
      (Android). The taxonomy is `include/tessera/hal/os_event.hpp` (48 `OsEventType` enumerators,
      category/order/coalescing/wake rules, `kOsEventTypeCount` compile-checked against the rules
      table) with `display.hpp` (`DisplayId`, `DisplayInfo`, `Orientation`), `event_reason.hpp` and
      `synthetic_events.hpp`; the platform-neutral halves are `src/hal/window/{os_event,display,
      event_reason,window_events,synthetic_events}.cpp`, and the window path projects onto the
      taxonomy through `os_event_type_for` (total, `static_assert`-checked table). `WindowMetrics`
      grows the display fields (`display`, `refresh_hz`, `work_area`, `orientation`, VRR/PiP, each
      with an `*_assumed` flag per ADR-023 rule 7) plus six new `WindowEventType` values
      (`RefreshRateChanged`, `WorkAreaChanged`, `DisplayAdded/Removed/Changed`, `ScaleChanged`); the
      struct is byte-packed and guarded by `kWindowMetricsSizeBudget` (384) with a `static_assert`.
      The platform halves are `src/platform/windows/window_display_win.cpp` +
      `window_display_messages_win.cpp` + `window_dpi_win.cpp` (per-monitor reads via
      `GetDpiForMonitor`/`shcore`, mode + work area, the display/settings message classification)
      and `src/platform/linux/x11_display.cpp` + `x11_randr_monitors.cpp` (`Xft.dpi`, `_NET_WORKAREA`,
      RandR monitors/modes, RandR event normalization), all split out so neither window TU grows.
      Evidence: `os_event` (`tests/unit/os_event_tests.cpp`) covers the taxonomy, ordering,
      coalescing, staleness, the total window-path mapping and the 48/18 counts; `os_event_display`
      (`tests/unit/harness/os_event_display_tests.cpp`) drives the four synthetic scripts (resize/DPI
      storm, hotplug, scale change, refresh change) through `SyntheticEventInjector` and the fake
      window's `poll_events`, asserting the recorded 60 Hz/1.0 assumptions and that an unknown event
      is ignored without a crash. Verified on Windows (Release, `/WX`) and Linux (`dev`): both build
      clean and the window/display/metrics/event suites pass; the full Linux failure set is identical
      to the pristine baseline (no Vulkan validation layer on that box). Not exercised: live
      hotplug/DPI on real second-monitor hardware (synthetic scripts are the deterministic evidence),
      and Wayland display capabilities (no producer in this slice).
- [x] #227: Effective opacity multiplies down the subtree (children fade with their parent) —
      `src/ui/paint/paint_pass.cpp` (ancestor product folded into every primitive), paint-cache key
      (`PaintCacheSignature::opacity_bits`), `Node::mark_subtree_dirty` on an animated opacity,
      `docs/design/paint-pass.md` §14.1 (non-isolated rule + deferred isolation seam), test
      `paint_opacity` (0.5 × 0.5 = 0.25, hit-testable `opacity: 0`, animation-driven subtree repaint).
- [x] #242: Renderer seam: render-pass break, `copy_target_region`, pooled offscreen target (glass) —
      `include/tessera/rendering/rhi/device.hpp` (RHI 1.1 op + contract),
      `src/rendering/gpu/{batched2d_seam,offscreen_target_pool}.cpp`,
      `src/rendering/backend/vulkan/src/vulkan_command_list_copy.cpp`,
      `docs/design/gpu/offscreen-layers.md`, `docs/design/paint-pass.md` §14, tests `renderer_seam`,
      `renderer_seam_gpu`, `rhi_null` (300-frame bounded pool, byte-identical no-break commands).
- [x] #244: `backdrop-filter` glass, two-pass Gaussian, damage rules, GPU composite (seam from #242,
      sampled target from #254) — `src/rendering/gpu/glass_compositor.cpp` (formerly
      `batched2d_glass.cpp`; `GlassCompositor::compose` via `Batched2DRenderer::draw_backdrop`:
      break -> region copy -> horizontal blur -> resume ->
      vertical blur + composite, bounded by `glassMaxBlurTargets`), `src/ui/paint/paint_sinks.cpp`
      (the real frame path; `GlassPaintStats` counts composites vs the bounded fallback),
      `src/app/window.cpp` + `window_recovery.cpp` + `frame_capture.cpp` (glass pipelines and limits;
      a glass frame renders into an offscreen target because a swapchain image is not a copy source),
      the `opacity` field in `tools/shaders/manifest.json` / `glass_blur.frag` / `glass_blur.wgsl`,
      docs `docs/specs/glass-v1.md` §3/§5/§8/§9 (with the `glass_ms` semantics pinned in
      `docs/specs/runtime-config-v1.md` §3), `docs/design/gpu/offscreen-layers.md` §5.1 and `docs/design/gpu/rhi.md` §5.1,
      `docs/design/paint-pass.md` §14, and the benchmark scenario in `tests/golden/perf/cpu_benchmark.txt`
      (`max_glass_paint_ms`, `glass_backdrops`); tests `glass_paint_null` (real sink, command order and
      every bounded fallback), `glass_paint_gpu` (real paint path pixels: analytic composite, kernel
      scan, half resolution, rounded clip, opacity, `blur(0)`, validation-clean), plus the existing
      `paint_glass`, `glass_damage` (static glass = zero frames), `glass_blur`, `glass_style`,
      `glass_config` and the unchanged image goldens.
- [x] #241: `tessera_benchmark`, a GPU-free 12k-node CPU benchmark with a committed budget —
      `tests/benchmarks/cpu/` (CTest `cpu_benchmark`), `tests/golden/perf/cpu_benchmark.txt`,
      measured table and the paint trigger in `docs/design/performance.md` §9.1.
- [x] #230: Logical properties (`*-inline-*`, `text-align: start/end`) and the direction contract —
      `src/ui/style/properties/logical_properties.cpp` (registry + shorthands + diagnostics),
      `src/ui/layout/layout_style.cpp` (Start/End edges), `layout_signature.cpp`,
      `src/ui/paint/paint_{properties,text,pass}.cpp` (mirrored borders and `text-align`),
      `docs/specs/stylesheet-v1.md` §11.1, `docs/specs/i18n-v1.md` §4/§7/§8.1, tests
      `logical_properties`, `logical_layout` (same stylesheet mirrors in LTR/RTL).
- [x] #235: The `::part()` pseudo-element in the stylesheet engine —
      `src/ui/style/{selector,selector_match,selector_parts,selector_support,selector_index}.cpp`,
      `component_parts.cpp` (`TESSERA_CSS_UNDECLARED_PART` for library components),
      `Node::set_part/set_component_name` (lazily allocated metadata, `sizeof(Node)` unchanged),
      `docs/specs/stylesheet-v1.md` §6.1–6.4/7.2/11/12/15/16, `compiled-stylesheet-v1.md` §2–5,
      tests `part_pseudo`, `part_attribute` (parse, specificity, cross-boundary matching, cascade,
      `@supports selector()`, blob round trip).
- [x] #247: `pointer-events`, `user-select` and `aspect-ratio` registered and implemented (#214) —
      `src/ui/style/{property_registry,interaction_values,interaction_style,supports,cascade}.cpp`,
      `src/ui/scene/node.cpp` (hit-test skip + selection gate), `src/ui/layout/layout_style.cpp`
      (explicit width+height win), `docs/specs/stylesheet-v1.md` §11, tests `interaction_style`,
      `property_registry`, `layout` height-wins. Covers #215 and #216; #217 lands per its fallback
      clause (`user-select: all` stays `UnsupportedValue`, static-text selection is a follow-up).
- [x] #248: `scroll-behavior`, `overscroll-behavior`, `overscroll-effect` and `scrollbar-gutter` wired to
      the scroll controller (#214) — `src/ui/style/{property_registry,property_value_validation,supports}.cpp`,
      `src/ui/scene/{scroll,scroll_animation}.cpp` (chain/smooth/gutter), `style::sync_scroll_style`,
      `src/ui/layout/{layout_style,layout_signature}.cpp` (gutter inset + dirty rule),
      `docs/specs/{stylesheet-v1,scroll-and-gestures-v1,animation-v1}.md`, test `scroll_properties`.
- [x] #249: native CSS Grid subset (now a formatting context); taffy stays a candidate only through an ADR (#214) —
      `src/ui/layout/{grid_engine.hpp,grid_layout.cpp,grid_placement.cpp,grid_tracks.cpp}` (engine internal
      to the layout package), `src/ui/style/grid_values.{hpp,cpp}` (one grammar for the validator,
      `@supports` and the engine), registry + `layout_signature` + scheduler dirty, `docs/specs/grid-v1.md`,
      tests `grid_layout` (box corpus, determinism, 1,000 items in 15 ms), `grid_signature`, `grid_style`.
- [x] #250: Test that the stylesheet registry matches the V1 matrix of `stylesheet-v1.md`; it uses a
      known-gaps allow-list that #247 to #249 empty — `docs/specs/stylesheet-v1.properties.txt`
      (source of truth, one `<kind> <name> <§11 row>` per line),
      `tests/unit/property_registry_matrix_tests.cpp` (walks both directions, names the property and
      its row, allow-lists are `kKnownGaps` — the four Grid names while #249 is open — and
      `kEngineInternal`), `src/ui/style/properties/property_registry_extra.cpp` (the `border` shorthand and the
      animation/transition names, which made `@supports (transition: none)`/`(animation: none)` true).
- [x] #213: Every registered property has a real effect or a recorded status —
      `docs/specs/stylesheet-property-status-v1.md` (per-longhand table, linked from
      `stylesheet-v1.md` §11), new consumers for `order` (`src/ui/layout/layout_engine.cpp`) and
      `visibility` (`Node::set_style_hidden`/`rendered()` gating paint, hit test, a11y, focus,
      damage), `PropertyRegistry::longhand_names()`, tests `property_effects` and `property_status`
      (the latter fails when the registry and the table disagree).
- [x] Style and paint gaps found by the tactile design mock and the Astryx theme model, one landing
      each (Chromium-measured, golden on lavapipe, property-status doc updated): #617 conic gradient,
      `mask`, `filter` (decided: conic gradient, then `mask`, then `filter`; a live `Path` is a
      rasterizer project, not a paint primitive —
      [`dials-and-gauges.md`](../../docs/design/dials-and-gauges.md)). All three trails have landed; see
      the #617 entry below for the evidence and the one remaining alias gap. Umbrella #618.
- [x] #613 `radial-gradient()` and the repeating forms — one grammar with two shape halves, radial
      painting by bounded 32×32 tessellation through the shared sink hook (so CPU and GPU emit
      identical geometry), repeating as a stop-list transform, gradient interpolation wired into
      keyframes — `src/ui/style/values/gradient_radial.cpp`, `src/ui/paint/paint_gradient.cpp`,
      `tests/unit/gradient_interpolation_tests.cpp` (PR #675). A layer is a whole `GradientValue`, so
      #613 and #614 compose in one stack: the paint path walks the layer list bottom to top and
      resolves each layer into the sink's own draw type.
- [x] #614 several background layers — `background-image` is a comma-separated layer list painted
      bottom to top, the `background` shorthand puts the colour on the final layer only, `url()` is
      rejected with a diagnostic — `src/ui/style/values/background_layers.cpp`,
      `tests/unit/background_layers_tests.cpp` (PR #676).
- [x] #617 conic-gradient, `mask` and `filter` (dials and gauges) — decided 2026-11-20 in
      [`dials-and-gauges.md`](../../docs/design/dials-and-gauges.md): conic gradient, then `mask`, then
      `filter`; **no `Path` route in V1** (a live `Path` needs paint-time rasterization and an
      animatable `d`, which is a project). Two of the three trails are done:
      **conic** (#680: `repeating-conic-gradient()`, 64×64 cell tessellation within 5/255 of
      Chromium); **mask** (`mask-image` on isolated layers, RHI 1.19 `DestinationIn`; the
      `mask-size`/`position`/`repeat`/`mode`/`origin`/`clip` longhands and the `mask` shorthand;
      `mask-composite` with RHI 1.21 `SourceOut`/`Xor`; the CPU twin and the lavapipe golden);
      **filter** (`blur()` and `drop-shadow()` on isolated layers, its own node field, subtree flag
      and damage walk). Each justified a renderer change, not a new shader: the offscreen layer pool
      now recycles inside the frame, caps bytes and trims idle, with refusals reported through
      `diagnostics::OffscreenPressureReporter` (PRs #928-#941, `runtime-config-v1.md` `offscreenMaxMb`
      / `offscreenIdleSeconds`). The eight filter **colour functions** (`brightness`, `contrast`,
      `grayscale`, `sepia`, `saturate`, `hue-rotate`, `invert`, `opacity`) landed in #942: measured in
      Chromium, packed up to three per `LayerFilterOp`, one 1:1 pass of the existing blur program
      (mode 3), no new RHI feature, and the CPU twin runs them too. A masked, filtered or
      isolated-opacity group is now **retained** across frames instead of re-rendered (#944: the
      layer target stays bound until a dependency dirties, with `layer_retain_*` and
      `paint_layer_retain` tests and a bench). The `-webkit-mask*` family closed it: the eight
      prefixed longhands are registry aliases of their canonical names (one computed value, folded at
      the expand step so the two spellings cannot fight in the cascade, the `-webkit-backdrop-filter`
      pattern), and the prefixed **shorthand** is mapped to `mask` *before* the registry dispatches,
      so it goes through the same layer parser and the same eight longhands rather than falling
      through to the single-value path. ctest `webkit_mask_alias` (the prefixed and canonical
      expansions are equal, including for values `mask` rejects) and the schema golden's eight new
      rows. All three trails are therefore closed.
- [x] #622 `:has()` and `@scope` — both supported, no named exception: `@scope` styles a component's
      subtree without a class on every descendant and `:has()` lets a rule reach a nested region it
      hosts, which is what ADR-064 item 6's nested theme region needs; the `:has()` walk is bounded
      by the subtree it visits and the index still narrows by subject compound first —
      `src/ui/style/selector/selector_has.cpp`, `docs/design/theme-scoping.md`,
      `tests/unit/theme_scoping_tests.cpp` (PR #676).
- [x] #620 `light-dark()` and #621 `color-mix()` — computed-value-time colour functions that resolve
      inside any value, `color-scheme` as the inherited branch selector, four interpolation spaces
      with premultiplied alpha — `src/ui/style/color/color_functions.cpp`, `tests/unit/color_functions_tests.cpp`
      (PR #665).
- [x] #612 inset `box-shadow` — the mirror of the outer shadow: painted inside the rounded border box
      above the background and below the content, one quad with the coverage inverted
      (`kInsetShadowModeBase`), the flattening sinks get the inverse strips —
      `src/ui/paint/paint_shadow.cpp`, `src/rendering/gpu/batched2d_shadow.cpp`,
      `tests/unit/paint_shadow_tests.cpp`, `tests/gpu/paint_shadow_cpu_tests.cpp` (PR #666).
- [x] #616 `text-shadow` — parsed, painted behind every glyph run of a block (a sink wrapper buffers
      the runs so a later line's shadow never darkens an earlier line's glyphs), interpolated, and
      layout/ink-box invariant — `src/ui/paint/paint_text_shadow.cpp`,
      `tests/unit/paint_text_shadow_tests.cpp` (PR #667).
- [x] #615 `clip-path` basic shapes — [ADR-068](../../decisions/ADR-068-clip-state-in-a-storage-buffer.md)
      (Accepted) moved clip state into a per-frame storage buffer so `ellipse()`, elliptical `inset()`
      radii and `polygon()` can reach the fragment shader with a CPU reference both agree on.
      Landed as library slices: #669 RHI 1.12 null + Vulkan, #671 `ClipStateTable` and shader on the
      buffer, #672 `circle()`/`ellipse()`/`inset()` (parser, shader, `CpuCanvas` shaped clip), #673
      `polygon()` with both fill rules (vertex pool, `Batched2DRenderer::push_clip_shape`; PR #911) and
      #674 shape interpolation (`animation/clip_path_interpolation.cpp`; PR #911). #670 landed: WebGPU storage buffers (#905) and Metal
      (PR #953: `bind_storage_buffer`, per-program fragment slots, the conformance check passes on the
      macOS runner; analytic gradients stay off on Metal). Paint wiring landed: the pass pushes the shape around the
      node's whole rendering (side-table cache records, CPU reference coverage, `paint_clip` tests). Hit testing landed:
      `sync_scene_style` stores the box-local shape on the node and hit tests reject points outside it. `path()` stays out of V1
      (fill-rule evaluation, no layer budget).
- [ ] Behavior hook engine and core hooks (ADR-064 item 7; waits for ADR-064 Accepted, after spikes
      #658 and #662): engine interface, registry and `press_feedback` #640, then #624 to #635.
- [ ] GPU for CPU-produced pixels (measured 2026-11-21 at 4K on the RX 5300M and the iGPU:
      ThorVG raster 14.9 to 30.9 ms, upload 4 to 6 ms CPU side, image resample 50 to 57 ms per
      miss; budget is 16.7 ms at 60 Hz, 4.2 ms at 240 Hz). Hypotheses are checked before an
      issue is `ready`: the per-call staging allocation was refuted as the upload cost (reuse
      saves under 2 ms; the memcpy is the cost), the `create_texture` tail is VMA block growth
      (60 ms per added block on the dGPU, a fresh block per 4K image on the iGPU), so #681 is
      rescoped to `write_region`, dirty-rect atlas uploads and a device-memory pool/pre-warm;
      hardware nearest sampling is not bit-exact with the CPU rule (wrong neighbor on every pixel
      at 2:1), so #682 (no CPU image resample) uses integer `texelFetch` nearest. Both GPUs
      measured are AMD; other vendors are untested. Vector paths go to a GPU compute
      tile rasterizer, owner direction "best performance, cost is not a criterion": #683 ADR + 4K
      spike (`spike`, amends ADR-057; full re-encode crosses 0.5 ms at about 28k segments, so
      GPU path generation is justified above roughly 30k segments), then #684 RHI 1.10 compute
      (waits for #683 Accepted and #669), then #685 the GPU path renderer (waits for #683 and
      #684), then #686 the glyph rasterization measurement. Measurement tool:
      `tests/gpu/batched2d/cpu_to_gpu_4k_measure.cpp`.
      Landed 2026-11-27 (PR #951): #685 the GPU path renderer — scale-independent documents
      (`GpuPathDocument`, cached by geometry), a device-resident arena for fill edges, strokes and dashes,
      the `PathRenderer` seam (`GpuPathRasterizer` implements it; `PathTextureCache::set_path_renderer`),
      the 27-scene corpus with a ThorVG tolerance table and lavapipe goldens
      (`tests/gpu/batched2d/path_raster_*`, `tests/golden/gpu/path_raster/`), the WGSL twin on WebGPU
      (Dawn and real Chrome), and `gpu_path_animated_measure`: RTX 4060 4K, CPU 0.04 ms per frame,
      GPU 1.25 ms sparse and 3.2 ms dense, 7.8 KB and 912 B written per frame (not literally zero;
      ADR-071 says why). #947 fixed (zero-length strokes). #686 measured (`docs/design/text-gpu-raster.md`
      section 6; follow-ups #948 and #949 landed, #950 open). Left: #689 (the GPU downscale was rejected on numbers).

## Added 2026-12-15 (priority track, ADR-141)

- [ ] Typed style values for every longhand, ADR-085 slices 2-7 — [#1807](https://github.com/thnak/Tessera/issues/1807); steady frame parses nothing, goldens byte-identical. Slices 2-7b landed (`src/ui/style/computed/computed_style.cpp`, `cascade_properties.cpp`, `stylesheet_blob_write.cpp`, `aggregate_values.cpp`, `shadow_values.cpp`, `transform_value.cpp`, `computed_value.cpp`, `theme_stylesheet.cpp`, `var_resolve.cpp`, `src/ui/scene/node_metadata.cpp`, `src/ui/scene/node_metadata_inline.cpp`, `src/ui/scene/inline_value_tables.cpp`, `src/compiler/codegen/src/nodes/emit_node_attributes.cpp`, `tools/codegen/inline_style_resolver.hpp`, `src/ui/paint/paint_typed.hpp`, `src/ui/layout/layout_length.cpp`, `tests/unit/stylesheet_blob_tests.cpp`, `tests/unit/typed_style_consumers_tests.cpp`, `tests/unit/typed_aggregate_tests.cpp`, `tests/unit/typed_inline_style_tests.cpp`, `tests/unit/typed_theme_token_tests.cpp`, `tests/unit/codegen_typed_style_tests.cpp`, `tests/unit/property_id_tests.cpp`); slice 7 remains ([#1871](https://github.com/thnak/Tessera/issues/1871); 7a done: window chrome scalar geometry typed; 7b done: self-contained inline keyword/colour/aggregate values, production callers on typed setters, text-name setter renamed `set_inline_style_text`; 7c done: typed inline declarations own no canonical text — 40-byte tagged union, text derived on demand; 7d done: `StyleDefaults` string tables deleted — canonical `kPropertyTable` views, `PropertyId` ids, typed initials parsed once, `src/ui/style/computed/style_defaults.cpp`). 7e done: `ComputedStyle` text entries are a lazy derived view (`src/ui/style/computed/computed_style_text.cpp`), typed reads on frame paths and cross-sheet typed inheritance rebase; 7f done: typed relative length units, border-spacing/scrollbar-color aggregates, typed keyframe transform interpolation, no counted style parse in frame interpolation/layout/window chrome input — `frame_alloc_probe` reads 0 for every `ParseKind`, memory probes unchanged; 7g done: typed paint samples/overlay, clip-path/mask/object-position aggregates, typed keyframe paint/scalar interpolation, steady paint/animation parse counters 0 (`typed_paint_animation_tests`); #1871 complete.
- [x] CSS `@import` inlined at build time — [#1804](https://github.com/thnak/Tessera/issues/1804); `src/ui/style/syntax/css_import.cpp`, `tools/codegen/css_import_resolver.cpp`, `tests/unit/css_import_tests.cpp`.
- [x] Attached stylesheets and scope proximity — [#1805](https://github.com/thnak/Tessera/issues/1805); `src/ui/style/stylesheet/scene_style_attach.cpp`, `scope_resolve.cpp`, `tests/unit/scene_style_attach_tests.cpp`.
- [x] Isolation boundary, `:host`, `::slotted` — [#1806](https://github.com/thnak/Tessera/issues/1806); `src/ui/style/stylesheet/compiled_stylesheet_match.cpp`, `scene_style_attach.cpp`, `tests/unit/selector_match_tests.cpp`, `tests/unit/scene_style_attach_tests.cpp`.

## Added 2026-12-17 (foundation gaps, Instrument mock)

- [x] `var()` in background/border/outline shorthands — [#1880](https://github.com/thnak/Tessera/issues/1880); `src/ui/style/properties/deferred_shorthand.cpp`, `src/ui/style/properties/property_registry.cpp`, `tests/unit/style_deferred_shorthand_tests.cpp`.
- [x] `calc()` in gradient stop positions — [#1881](https://github.com/thnak/Tessera/issues/1881); `src/ui/style/values/gradient_mixed.cpp`, `tests/unit/gradient_stop_positions_tests.cpp`.
- [x] Per-side border shorthands — [#1882](https://github.com/thnak/Tessera/issues/1882); `src/ui/style/properties/property_registry_extra.cpp`, `tests/unit/property_registry_matrix_tests.cpp`.
- [x] Remaining Instrument property gaps — [#1883](https://github.com/thnak/Tessera/issues/1883). Slices 1-6 landed: `inset-block*` (`src/ui/style/properties/logical_properties.cpp`), `font` shorthand (`src/ui/style/properties/property_font.cpp`, `tests/unit/style_font_shorthand_tests.cpp`), ignored font-smoothing/`clip` (`tests/unit/style_ignored_legacy_tests.cpp`), `var()` in filter/backdrop-filter (`tests/unit/filter_value_tests.cpp`), `background-size`/`background-position`/`background-repeat` (`src/ui/style/values/layer_geometry.cpp`, `src/ui/style/properties/property_background.cpp`, `src/ui/paint/paint_background_geometry.cpp`, `tests/unit/background_geometry_tests.cpp`, `tests/unit/paint_background_geometry_tests.cpp`; `docs/design/background-layer-geometry.md`), and SVG paint properties `fill`, `stroke`, `stroke-width`, `stroke-linecap` (`include/tessera/foundation/value/property_list.def`, `src/ui/style/values/svg_paint_values.cpp`, `src/ui/paint/paint_vector.cpp`, `src/ui/paint/paint_sinks.cpp`, `tests/unit/paint_vector_css_tests.cpp`, `tests/unit/property_registry_tests.cpp`).
- [x] `capture_frame` advances CSS keyframe animations under `advance_seconds` — [#1744](https://github.com/thnak/Tessera/issues/1744); verified by PR #1762: the stepped capture clock already samples animations at accumulated time (`tests/unit/app_capture_animation_tests.cpp`, `AppHost::interpolation_view()`).

## Added 2026-12-18 (ADR-142 process platform, landing 2)

- [x] Process-level `hal::Platform` loop switch (#1853) — landing 2: one OS connection and loop per process on Win32 (`src/platform/windows/platform_win32.cpp`, `win32_connection.{hpp,cpp}`), X11/Wayland (`src/platform/linux/platform_linux.cpp`, `x11_connection.{hpp,cpp}`, shared `WaylandConnection`), Android (`src/platform/android/platform_android.cpp`) and Web (`src/platform/web/web_platform.{hpp,cpp}`, HostPumped driven by `requestAnimationFrame`); `WindowDevice` is the `LoopClient` and owns the platform; `WindowHost::run` is the one-window group over `WindowDevice::run_host`; `WindowHost::Impl::idle`, `Window::wait_for_events`/`supports_infinite_wait`/`set_wake_source`/`wake_source`, `window_wait.hpp`, `x11_wake_poll.hpp` and the free `hal::create_window` are deleted. Accessibility host and `TimerHost` take the platform; tests ported to `Platform::pump` keep their assertions, and `platform_loop_tests` covers N windows plus a window-less source in one run. Followed by landings 3-6.

## Added 2026-12-18 (ADR-142 process platform, landing 3)

- [x] Process-level displays and appearance (#1853) — landing 3: `Platform::displays()`/`appearance()` now carry the display topology and OS appearance snapshot; X11 selects one RandR subscription and Wayland one wl_output registry per process (`src/platform/linux/platform_x11.cpp`, `platform_wayland.cpp`, `platform_linux.cpp`, shared `WaylandOutputs` in `window_wayland_output.{hpp,cpp}`), and the Linux appearance watcher is one process source (`src/platform/linux/appearance_state.hpp`); `Window::displays`, `Window::display_refresh_hz` and `Window::appearance` are deleted and `src/app/window.cpp`/`window_lifecycle.cpp` read the platform once per tick (creation refresh resolved from `Platform::displays()` plus `WindowMetrics::display`). Tests ported with their assertions: `window_wayland_displays_tests` (platform topology), `os_event_display_tests` (platform topology plus fake window events), `app_host_appearance_tests` (platform snapshot plus fake window events); X11/Win32/Wayland tests read via the platform. Remaining: landings 4-6 (system events, OS services, docs sweep and dead-helper cleanup).

## Added 2026-12-18 (ADR-142 process platform, landing 4)

- [x] Process-level system events (#1853) — landing 4: `Platform::inject_system_event` and `poll_system_events` work on every platform through the shared bounded `SystemEventQueue` (`src/hal/platform/system_event_queue.hpp`, `src/hal/platform/system_event.cpp` in `tessera_hal_metrics`), with injection, per-display coalescing and section-3 order shared with `ManualPlatform`. The Win32 platform owns a message-only window (`src/platform/windows/win32_system_window.{hpp,cpp}`) for display-configuration (`WM_DISPLAYCHANGE`, monitor arrival/removal, work area) and appearance (`WM_SETTINGCHANGE` areas, `WM_THEMECHANGED`) broadcasts; X11's one `X11Connection` offers RandR events to the process observer and the shared appearance watcher publishes `ThemeChanged`/`ReducedMotionChanged` (`src/platform/linux/platform_x11.cpp`, `x11_connection.*`, `x11_display.*`), and Wayland's shared `wl_output` table and appearance watcher do the same (`src/platform/linux/platform_wayland.cpp`, `window_wayland_output.*`, `src/hal/platform/system_event_mapping.hpp`). `WindowHost` drains `poll_system_events` once per tick beside the window events and forwards the ordered batch through `app::LifecycleSink::on_system_events`; `appfw::Application::dispatch_system_events` maps Suspend/Resume/ShutdownRequested/MemoryPressure and publishes through the new observable `appfw::SystemEventBridge` (`include/tessera/appfw/system_event_bridge.hpp`). Tests: `system_event_platform` (appearance delta + shared queue rules), `system_event_bridge` (every event class at the tick boundary, ordered/coalesced, bridge flush, lifecycle/pressure mapping), `web_platform` injection, `window_wayland_displays` platform `SystemEvent`s, X11 injection, and the Win32 message-only `WM_DISPLAYCHANGE` path in `window_win32`. Android/Web use the same queue; Win32 and Android legs were implemented but not locally compiled on Linux. Remaining: landings 5-6 (OS services, docs sweep and dead-helper cleanup).

## Added 2026-12-18 (ADR-142 process platform, landing 5)

- [x] Process-level OS services (#1853) — landing 5: `Platform::clipboard()` is the one process clipboard and the free `hal::create_native_clipboard()` is removed from the public header; each platform constructs its backend through a private HAL factory (`src/hal/clipboard/clipboard_internal.hpp`), `WindowHost` lends `&platform->clipboard()` to the context menu and static-selection bridge (and exposes `WindowHost::platform()` for app shells), and the Win32 shell back end borrows `Platform::clipboard()` instead of creating its own (`src/platform/windows/shell_win32.*`; the Notes sample passes the group platform). `TrayHost` and `NotificationHost` get their own headers (`include/tessera/hal/tray_host.hpp`, `notification_host.hpp`) and the default slots return null and report `TESSERA_PLATFORM_UNSUPPORTED` once per platform instance via `platform_services_tests`; the Android and Web shell back ends keep their unchanged unsupported clipboard paths. Existing clipboard contract tests pass unchanged. Remaining: landing 6 (docs sweep and dead-helper cleanup).

## Added 2026-12-18 (ADR-142 process platform, landing 6)

- [x] Documentation sweep and dead-helper cleanup (#1853) — landing 6: rewrote `docs/design/hal.md` sections 1.2, 1.3, 1.4, 3 and the platform matrix, `docs/design/multi-window.md`, `docs/design/tray-apps.md` and `docs/specs/os-events-v1.md` to the process platform, and updated the remaining active design/spec/guide references to `Platform::displays`, `Platform::appearance`, `Platform::pump`/`run` and `ManualPlatform`. Deleted dead helpers left by earlier slices (`src/platform/linux/x11_randr.{hpp,cpp}`, `x11_display_id`, `win32_display_id`, `query_win32_display_refresh_hz`, `win32_fullscreen_has_restore`, `win32_read_dropped_files`, `win32_dropped_file_count`). Repository symbol search for the removed section-3 symbols is empty in code; focused platform/window/shell tests and all gates pass. Issue #1853 closed.

## Added 2026-12-18 (ADR-146 frame graph, landing 1)

- [x] Frame-graph model, compiler and plan cache (#1854) — landing 1: `include/tessera/rendering/frame_graph/` (`frame_graph_types.hpp`, `frame_graph.hpp`, `compiled_frame_graph.hpp`, `frame_graph_plan_cache.hpp`, `frame_graph_executor.hpp`), `src/rendering/frame_graph/` and library `tessera_frame_graph`; declaration validation with stable `std::expected` errors, culling of dead passes, RAW/WAR/WAW and explicit dependency ordering with deterministic declaration-order tie-break, cycle detection, conservative compute/transfer queue resolution, `CompileKey`-keyed plan cache, and null-backend pass recording (`frame_graph_compile`, `frame_graph_order`, `frame_graph_record`, `frame_graph_resources`). No product path calls it yet; landings 2-6 (transitions/barriers/transient resources and aliasing, wholesale four-path replacement with persistent frame target and damage-aware presentation, feature nodes #1850/#1302/#1835/#1836/#1848, OS compositor layers, async compute/diagnostics sweep) remain.

## Added 2026-12-18 (ADR-146 frame graph, landing 2 graph-side)

- [x] Frame-graph transitions and transient planning (#1854) — landing 2 graph-side: `ResourceDesc::initial_state`/`final_state`, `ResourceTransition` and `TransientAllocation` (`include/tessera/rendering/frame_graph/frame_graph_types.hpp`); the compiler derives batched per-pass abstract state transitions sorted by resource, terminal transitions to declared final states, and `transient` lifetime intervals with deterministic pooled bucket slots and memory-aliasing groups when `kCapabilityMemoryAliasing` is set (`src/rendering/frame_graph/compiled_frame_graph.cpp`); tests `frame_graph_order`, `frame_graph_resources`. Remaining landing 2: render-pass grouping at execution; then landings 3-6 (window-path switch, feature nodes, OS compositor layers, async compute/diagnostics).

## Added 2026-12-18 (ADR-146 frame graph, landing 2 RHI seam)

- [x] RHI 1.31 abstract resource transitions (#1854) — landing 2 RHI seam: `include/tessera/rendering/rhi/resource_state.hpp` (`ResourceState`, `ResourceStateTransition`, shared `validate_resource_state_transition`), the defaulted `CommandList::transition_resources(span)` in `include/tessera/rendering/rhi/device.hpp`, and `kRhiVersionMinor = 31` with the contract updated in `docs/design/gpu/rhi.md`; backends lower it in `src/rendering/null/` (deterministic CRT/2 record in `NullCommandStats`), `src/rendering/backend/vulkan/src/vulkan_resource_state.cpp` (image/buffer barriers with tracked target layout), `src/rendering/backend/d3d12/src/d3d12_resource_state.cpp` (transition barriers), WebGPU/Metal (validated pass boundary, API-tracked states); tests `resource_state_null` (validation matrix, order, no-op, render-pass refusal) and `resource_state_vulkan` (lavapipe clean with validation and synchronization validation). Existing RHI tests unchanged; remaining landings 3-6: window-path switch, feature nodes, OS compositor layers, async compute/diagnostics.

## Added 2026-12-18 (ADR-146 frame graph, landing 2 execution)

- [x] Frame-graph execution, bindings and render-pass grouping (#1854) — landing 2 execution: `CompiledFrameGraph` now retains `resources()` descriptors, `resource_used()` and `render_passes()` groups (`RenderPassGroup` + `CompiledPass::render_pass`); `render_pass_grouping.cpp` merges adjacent Graphics passes with one color attachment, no DepthAttachment write, no multiple color attachments and an empty transition batch, breaking on non-Graphics/Custom or transition-bearing passes. `record_frame_graph(plan, commands, bindings, scratch)` in `frame_graph_executor.cpp` validates `FrameGraphResourceBinding`s against each used resource's kind/descriptor, emits each compiled pass transition batch and the terminal batch via `CommandList::transition_resources()` outside render passes, opens one RHI render pass per group around its callbacks, and refuses atomically (before recording) on invalid plan/binding/transition/scratch. Tests: `frame_graph_execute` (grouping + exact null transition/command order + atomic refusals), `frame_graph_grouping` (merge/break rules), and `frame_graph_vulkan` (lavapipe grouped clear + transfer readback, validation and synchronization validation clean); existing frame-graph tests ported to bindings/scratch and managed-pass callbacks. Remaining landings 3-6: window-path switch, feature nodes, OS compositor layers, async compute/diagnostics.

## Added 2026-12-20 (ADR-146 frame graph, landing 5 seam)

- [x] OS compositor layer seam and window registry (#1854) — landing 5 first slice: an additive HAL seam (`include/tessera/hal/compositor_layer.hpp`) describes one OS layer for a special surface — physical extent, alpha mode, signed z-order relative to the UI target and other layers, visibility/opacity/translate-scale transform, and hit-test policy (pass-through, input-owning native child, UI-owned region); `Platform::compositor()` owns the process compositor object (null on X11/Web/Wasm, the documented in-target fallback) and a live layer exposes the opaque native handle the RHI builds its presentation surface from. `include/tessera/hal/manual_compositor.hpp` is the deterministic fake that records every call and produces the canonical `(z_order, creation sequence)` order. The window owns layer lifetime through `WindowLayerRegistry` (`src/app/window_layer_registry.hpp`) and `WindowHost::compositor_layers()` (`include/tessera/app/window_compositor_layers.hpp`) with `create`/`destroy`/`find`/`mark_dirty` (`src/app/window_layers.cpp`); a dirty visible layer requests a frame through the existing layer-hook path, the driver presents the UI target, then presents dirty layers in order, and a device loss drops every layer handle for one lazy recreation on the recovery frame. With no layers registered the frame plan, goldens and idle behavior are unchanged (no graph pass is added; an OS present is not a recorded command). Tests: `compositor_layer` (seam, fake, z-order, lifecycle, visibility/opacity/transform, hit-test, idle, device loss) and `window_layer_registry` (ownership, present order, idle, recovery). Remaining: DirectComposition backing on Windows, the Wayland `wl_subsurface` path (process-level `wl_compositor`/`wl_subcompositor` binding, input region, synchronized commit, viewporter/alpha-modifier for scale/opacity; needs a live compositor), X11 external-texture/child-window fallback validation, layer frame pacing/damage measurements and the special-surface sample tests.
