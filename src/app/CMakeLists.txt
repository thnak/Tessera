# SPDX-License-Identifier: MIT

# The app host (docs/design/app-host.md): the production frame loop that composes style, layout,
# scene sync, damage and paint for one scene root. It never touches a window, swapchain or GPU
# device; window runners and headless tests drive it.
add_library(tessera_app STATIC
    host.cpp
    # The framework window shell (ADR-044, window-chrome-v1.md): the resolved chrome record, the
    # caption geometry, the platform decision, and the WindowChrome title bar nodes.
    host_chrome.cpp
    window_chrome_model.cpp
    window_chrome_bar.cpp
    # BackRequested dispatch (issue #445): overlay, then route handler, then unhandled.
    host_back.cpp
    # The repaint latches: a full repaint, and the carried regions of an unpainted frame (ADR-083
    # follow-up 10). Split out of host.cpp, which is at its size budget.
    host_repaint.cpp
    host_impl.hpp
    # Static-text selection behind the router's borrowed seam (issue #1326 slice 2): the one TU
    # that may name the controller, the paint geometry and the hal clipboard together; the router
    # in `tessera_scene` sees only plain data through it.
    ../ui/scene/static_selection.cpp
    ../ui/scene/static_selection_select_all.cpp
    ../ui/scene/static_selection_extent.cpp
    ../ui/scene/static_selection_extent.hpp
    ../ui/scene/static_selection_drag.cpp
    ../ui/scene/static_selection_drag.hpp
    # The touch-handle half (issue #1326 tail, G-02): grab-dot geometry, hit testing and the
    # endpoint-anchored press a touch handle drag installs.
    ../ui/scene/static_selection_handles.cpp
    ../ui/scene/static_selection_handles.hpp
    # Drag-select autoscroll (issue #1326 tail): one scroll step per frame at a viewport edge,
    # re-hitting the moving content so the endpoint follows it.
    ../ui/scene/static_selection_autoscroll.cpp
    # The accessibility-facing half (issue #1326 tail T3b): describe the settled selection as
    # per-node segments + caret, and install an AT-SPI caret/range request through the controller.
    ../ui/scene/static_selection_accessible.cpp
    ../ui/scene/static_selection_state.hpp
    ../ui/scene/static_selection_scope.cpp
    ../ui/scene/static_selection_scope.hpp
    static_selection_bridge.hpp
    # The adaptive-quality ladder of AppHost::Impl (god-type audit slice 10): the controller, its
    # diagnostics recording, and the two application rules a decision implies.
    quality_stage.cpp
    quality_stage.hpp
    # The adapters binding that stage to the real host state. Kept out of host.cpp, which is already
    # at its size budget.
    host_quality.cpp
    host_theme.cpp
    # The OS appearance rule of issue #187 (`AppHost::set_appearance`): a media-affecting change
    # re-resolves the cascade. Split out of host.cpp, which is at its size budget.
    host_appearance.cpp
    # The viewport rule of issue #436 (`resize` / `set_window_metrics`): the window IS the media
    # context, and the cascade is re-resolved only when a `@media` answer can actually change.
    host_viewport.cpp
    # The direct-paint half of AppHost (#1112, ADR-135): the one PaintContext paint_scene builds
    # and the effective node paint hook it forwards. Split out of host.cpp, at its size budget.
    host_paint.cpp
    # The per-frame diagnostics record (Phase 1): one FrameDiagnosticsSample per end_frame.
    host_diagnostics.cpp
    # Whether the selector tree and its memo survive a restyle, and which subtrees recompute.
    host_style_tree.cpp
    host_attached_sheets.cpp
    # The ADR-041 settle loop's host half (issue #693): the shared restyle-and-layout sequence, the
    # publish-and-run step and the loop's two hooks. Split out of host.cpp, which is at its budget.
    host_settle.cpp
    # ADR-139 presence host glue (caps/query/diagnostic callbacks, settle rounds, focus recovery).
    host_presence.cpp
    # View transitions (ADR-139): split update/capture lifecycle and shared-element capture.
    host_view_transition.cpp
    view_transition_gpu.cpp
    view_transition_gpu_capture.cpp
    view_transition_gpu_style.cpp
    navigation_transition.cpp
    # The `useBreakpoint()` half of issue #692: the size class from the media context, pushed to the
    # registered consumers after a size change.
    host_environment.cpp
    # Embedded stylesheet registration (ADR-048). Split out of host.cpp, which is at its size
    # budget.
    host_stylesheets.cpp
    # The layout-unchanged gate (issue #735, slice A): when a restyle provably kept every layout
    # input, reuse the previous result instead of rebuilding the layout input and hashing it.
    # Split out of host.cpp, which is at its size budget.
    host_layout_gate.cpp
    host_layout_gate_reason.cpp
    layout_input_dirt.cpp
    layout_input_keep.cpp
    host_verify.cpp
    host_overlay.cpp
    host_context_menu.cpp
    host_scroll.cpp
    host_accessors.cpp
    safe_area_state.cpp
    safe_area_state.hpp
    system_motion.cpp
    window_config.cpp
    window_config.hpp
    # The one accessibility controller WindowHost owns (issues #185/#186). It is platform-neutral
    # C++ over the HAL window seam and the accessibility bridges, so it lives in this always-built
    # library (not the Vulkan-gated window driver) and the app-level tests drive it with fakes.
    accessibility_host.cpp
    accessibility_host_atspi.cpp
    accessibility_host_facade.cpp
    # The pull-side backend Android needs (issue #189): the platform asks for one node at a time
    # instead of being pushed a tree, so this half publishes into a shell-owned SnapshotProvider
    # and drains the actions the platform queued into it.
    accessibility_host_provider.cpp
    accessibility_host.hpp
    accessibility_host_impl.hpp
    # The two WindowHost::Impl state clusters that carry policy but no lifecycle coupling
    # (god-type audit slice 9): the GPU frame-time signal and the adaptive render-scale targets.
    # Both need only the RHI seam, so they live in this always-built library (not the Vulkan-gated
    # window driver) and a null-device test drives them.
    frame_time_probe.cpp
    frame_time_probe.hpp
    # Present-interval percentiles for the benchmark report (docs/design/benchmark-vs-qt.md).
    frame_times.cpp
    # The activity guard beside IdlePolicy (docs/design/appfw-vs-gpui.md section 9 item 4): the
    # refcounted "do not suspend while this runs" table the window driver parks against. In this
    # always-built library (not the Vulkan-gated driver) beside the other policy-without-lifecycle
    # state, over the RHI-free diagnostics edge `tessera_layout` already publishes.
    activity_guard.cpp
    # The benchmark JSON line (`--bench-out`), in the schema of tools/bench/qt.
    bench_report.cpp
    scaled_targets.cpp
    scaled_targets.hpp
    # The persistent frame target of ADR-083 (one window-owned target, retired on resize).
    frame_target.cpp
    frame_target.hpp
    # Its damage-only composite: what each swapchain image misses, and the retention canary.
    composite_damage.cpp
    composite_damage.hpp
    retention_canary.cpp
    retention_canary.hpp)

target_include_directories(tessera_app PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

# The adaptive-quality controller is private runtime state (src/runtime/adaptive_quality.hpp, like
# this module's own window_config.hpp); the host owns it but app code never sees the type.
# `src/app` itself is on the path so the selection bridge TU in src/ui/scene (compiled into this
# target) finds its own header.
target_include_directories(tessera_app PRIVATE
    ${PROJECT_SOURCE_DIR}/src/runtime
    ${PROJECT_SOURCE_DIR}/src/app)

target_link_libraries(tessera_app PUBLIC
    tessera_accessibility
    tessera_frame
    tessera_view_transition_host
    tessera_hal_window
    tessera_layout
    tessera_animation
    tessera_animation_style
    tessera_paint
    tessera_scene_style
    # The RHI seam only: ScaledTargets creates offscreen render targets through it, and stays
    # backend-agnostic (the null backend in tests, Vulkan in the window driver).
    tessera_rhi
    # The display-aware AA resolver (`window_config.cpp`, docs/design/display-aware-rendering.md).
    tessera_scale
    tessera_style_theme
    tessera_scene
    # A generated VirtualList uses `ItemGeometry` (and the host realizes its rows after layout), so
    # every app target links the geometry runtime instead of each app adding it (issue #1218).
    tessera_virtual
    # The window size classes and the environment consumer set (issue #692).
    tessera_responsive
    tessera_runtime
    # `host_context_menu.cpp` (issue #1327) builds and activates the default text context menu
    # through the editing runtime, and the static-selection colony (issue #1326 slice 2) names
    # the text controller and the hal clipboard the same way; both are leaves above
    # `tessera_scene`, so linking them here cannot cycle, and app consumers already pull the
    # same libraries in.
    tessera_text_edit
    tessera_hal_clipboard
    tessera_diagnostics)

target_compile_features(tessera_app PUBLIC cxx_std_23)

if (WIN32)
    target_link_libraries(tessera_app PRIVATE user32)
endif ()

# The underlay/overlay frame-graph pass declaration (ADR-146 landing 4, issue #1850): it names only
# the frame graph and the public hook type, no WindowHost or Vulkan object, so it is always built and
# its null-backend test runs on every configuration.
add_library(tessera_frame_layers STATIC
    frame_layer_pass.cpp)
target_include_directories(tessera_frame_layers PUBLIC
    ${PROJECT_SOURCE_DIR}/include)
target_include_directories(tessera_frame_layers PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tessera_frame_layers PUBLIC tessera_frame_graph)
target_compile_features(tessera_frame_layers PUBLIC cxx_std_23)

# The window driver: owns the platform window, Vulkan device/swapchain, Batched2D renderer and the
# font/text stack, and runs the AppHost loop against real input and presentation. Vulkan is the
# native backend (WebGPU is the Wasm/design-time one).
#
# Android is cross-compiled but DOES have a window backend now (src/platform/android adopts the
# ANativeWindow the host owns), so the gate admits it. Every other cross-compiling target (iOS,
# Wasm) still has no window backend and is excluded.
if (TESSERA_BUILD_VULKAN AND (NOT CMAKE_CROSSCOMPILING OR ANDROID))
    add_library(tessera_app_window STATIC
        # What an app needs around its windows: queue, I/O worker, frame hooks (issue #1238).
        app_runtime.cpp
        frame_capture.cpp
        # The updater health report after the first presented frame (#1862).
        health_report.cpp
        health_report.hpp
        window.cpp
        # The window's display-aware AA policy resolution and application (display-aware-rendering
        # section 6), shared by creation and the metrics-change path.
        window_aa.cpp
        # WindowHost's accessibility adapters (issues #185/#186): the paint->a11y style provider and
        # the action execution on the scene, outside window.cpp's size budget.
        window_accessibility.cpp
        window_backdrop_request.cpp
        window_backdrop_request.hpp
        window_cursor.cpp
        # The P1 chrome sequence and the caption regions (window-chrome-v1.md sections 5 and 8.1).
        window_chrome_wire.cpp
        window_cursor.hpp
        window_ime.cpp
        # Font faces loaded off the UI thread and the first-frame hold (issue #1859).
        font_faces.hpp
        font_load.cpp
        font_load.hpp
        window_fonts.cpp
        window_text_input_rect.cpp
        window_text_input_rect.hpp
        window_text_input_surrounding.cpp
        window_text_input_surrounding.hpp
        # The shared device, per-device caches and runtime loop one app's windows present through
        # (issue #228, docs/design/multi-window.md).
        window_device.cpp
        window_device_pipelines.cpp
        # The app-side pipeline cache wiring (ADR-145, issue #1860): the background store read,
        # the teardown write and the optional-pipeline pre-warm scheduler.
        pipeline_cache_service.cpp
        pipeline_cache_service.hpp
        # A replaced device generation is freed from the loop once its cache worker is done.
        device_retirement.cpp
        device_retirement.hpp
        # The group's async effect services (ADR-104 follow-up 3, issue #1524).
        window_async_effects.cpp
        window_async_effects.hpp
        # `useFileDialog` (issue #1905): the shell module's dialogs behind the behavior seam.
        shell_file_dialogs.cpp
        shell_file_dialogs.hpp
        window_file_dialogs.cpp
        window_file_dialogs.hpp
        # The frame path: acquire, paint, present, and the swapchain pacing sample. Split out of
        # window.cpp when the multi-window refactor pushed it past its size budget.
        window_frame.cpp
        # Window-wide view transitions (issue #1810): the driver's controller/compositor wiring,
        # the readable frame target compose and the captured old image.
        window_view_transition.cpp
        # The blocking run loop: the paced per-window half of the group's shared tick.
        window_run.cpp
        # The host-driven loop (issue #1852): one bounded iteration an app-owned event loop
        # (ASIO, a game loop, a host toolkit) calls, plus the deadline and wake-handle queries
        # that let it sleep correctly. The alternative to run(), never a nested one.
        window_pump.cpp
        # The public WindowHost forwarding surface (issue #1251): split out of window.cpp when
        # the prepared-sheet constructors pushed it past its size budget.
        window_host_api.cpp
        window_impl.hpp
        window_impl_constants.hpp
        window_internal.hpp
        window_caret.cpp
        # The settled park's prompt wakes (caret flip deadline, scale step in flight),
        # beside the tickers that own them but out of window_impl.hpp's size budget.
        window_idle_park.cpp
        window_lifecycle.cpp
        window_lifecycle_seam.cpp
        # Prefetch on reactivation (#1859): the group's asset ranges, warmed from the resume edge.
        window_prefetch.cpp
        window_host_services.cpp
        window_notices.cpp
        # The offscreen layer pool's counters, once-per-run warning and idle release.
        window_offscreen.cpp
        # The diagnostics overlay panel (issue #1024), drawn after the scene when `diagnosticsOverlay`
        # is on.
        window_overlay.cpp
        window_overlay.hpp
        # The frame path as a frame-graph configuration (ADR-146 landing 3): configuration planner,
        # paint/compose pass bodies and the graph execution seam.
        window_frame_graph.cpp
        window_frame_passes.cpp
        # OS-compositor layers (ADR-146 section 4, landing 5, #1854): the window's layer registry
        # and the platform-compositor creation path.
        window_layers.cpp
        window_recovery.cpp
        # The SVG stack the group paints vector nodes through: document and texture caches plus the
        # GPU path rasterizer (ADR-071), built with the other per-device caches.
        window_vector.cpp
        window_vector.hpp
        # The raster-image stack: decode and texture caches for `Image` nodes (#1299).
        window_image.cpp
        window_image.hpp
        # The lazy network-image host the device installs (#1300): no thread or socket until the
        # first `https://` Image.
        window_net_images.cpp)

    target_include_directories(tessera_app_window PUBLIC
        ${PROJECT_SOURCE_DIR}/include)
    target_include_directories(tessera_app_window PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR})

    target_link_libraries(tessera_app_window PUBLIC
        tessera_accessibility
        tessera_app
        # Issue #1611: the group's built-in TimerHost service (WindowDevice::services()).
        tessera_appfw_core
        # `bind_behaviors` (tessera/app/behavior_host.hpp) and every generated component that uses a
        # behavior hook (issue #1183): a window app links the behavior engine through the driver.
        tessera_behavior
        tessera_gpu
        # The native clipboard behind the default text context menu (issue #1327).
        tessera_hal_clipboard
        tessera_hal_platform
        tessera_hal_window
        tessera_input_pump
        tessera_paint
        tessera_path
        tessera_rhi_vulkan
        # The null backend (issue #228): a `WindowDevice` may be created with `Backend::Null` so the
        # multi-window acceptance can prove device sharing on a headless lane, where no presentation
        # surface exists. It is a leaf library, so linking it costs nothing on the production path.
        tessera_rhi_null
        tessera_scale
        tessera_text
        tessera_text_edit
        tessera_text_render
        # ADR-146 landing 3: the window frame's graph configuration and transition planning.
        tessera_frame_graph
        # ADR-146 landing 4: the underlay/overlay pass declaration (issue #1850).
        tessera_frame_layers
        # The view-transition host (issue #1810): controller/compositor glue and the frame plan.
        tessera_view_transition_host)
    # Network images (#1300): the device's lazy `NetImageHost` and the platform transport.
    target_link_libraries(tessera_app_window PRIVATE tessera_appfw_net_image)
    # ADR-145 (issue #1860): the data-side pipeline cache store and the pre-warm scheduler. Public
    # since `AppRuntime::open_storage` hands an app a `Storage`, over the native file system.
    target_link_libraries(tessera_app_window PUBLIC tessera_appfw_storage)
    target_link_libraries(tessera_app_window PRIVATE tessera_hal_filesystem)
    # The launcher-side updater module only (no network code): the health report writes its state.
    target_link_libraries(tessera_app_window PRIVATE tessera_appfw_update_launch)
    # `useFileDialog` (issue #1905): the shell module and this platform's dialog back end.
    target_link_libraries(tessera_app_window PRIVATE tessera_appfw_shell)
    if (WIN32)
        target_link_libraries(tessera_app_window PRIVATE tessera_appfw_shell_win32)
    elseif (UNIX AND NOT APPLE AND NOT ANDROID)
        target_link_libraries(tessera_app_window PRIVATE tessera_appfw_shell_linux)
    endif()

    # The Direct3D 11 old-device backend (Windows, TESSERA_BUILD_D3D11, ADR-150): selected per group
    # with WindowDeviceOptions::backend = rhi::Backend::D3D11.
    if (TESSERA_BUILD_D3D11)
        target_link_libraries(tessera_app_window PUBLIC tessera_rhi_d3d11)
        target_compile_definitions(tessera_app_window PUBLIC TESSERA_HAS_D3D11)
    endif()

    # The Direct3D 12 backend (Windows, TESSERA_BUILD_D3D12): selected per group with
    # WindowDeviceOptions::backend = rhi::Backend::D3D12.
    if (TESSERA_BUILD_D3D12)
        target_link_libraries(tessera_app_window PUBLIC tessera_rhi_d3d12)
        target_compile_definitions(tessera_app_window PUBLIC TESSERA_HAS_D3D12)
    endif()

    target_compile_features(tessera_app_window PUBLIC cxx_std_23)
endif()

# The web app driver (issue #1023, ADR-046): the Emscripten counterpart of the window driver above.
# It runs the same AppHost frame against the page's WebGPU device and canvas surface (src/platform/web)
# and the DOM input queue, with the text and vector stacks of the window driver on that device. The
# WGSL pipelines register by id, so it names no Vulkan header.
if (EMSCRIPTEN)
    add_library(tessera_app_web STATIC
        web_driver.cpp
        web_driver.hpp
        web_gpu_stack.cpp
        web_gpu_stack.hpp
        text_stack.hpp
        window_vector.cpp
        window_vector.hpp
        window_image.cpp
        window_image.hpp)
    target_include_directories(tessera_app_web PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(tessera_app_web PUBLIC
        tessera_app
        tessera_gpu
        tessera_input_pump
        tessera_paint
        tessera_path
        tessera_text
        tessera_text_render
        tessera_web_gpu
        tessera_webgpu)
    target_compile_features(tessera_app_web PUBLIC cxx_std_23)
endif ()
