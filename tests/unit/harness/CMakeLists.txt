# SPDX-License-Identifier: MIT

# Headless harness protocol tests; the slice registers its own executables and ctest names here so
# no two slices edit `tests/unit/CMakeLists.txt` at the same time.

add_executable(harness_framing_tests
    framing_tests.cpp)

target_link_libraries(harness_framing_tests PRIVATE tessera_harness)

add_test(NAME harness_framing COMMAND harness_framing_tests)

add_executable(harness_transport_tests
    transport_tests.cpp)

target_link_libraries(harness_transport_tests PRIVATE tessera_harness)

add_test(NAME harness_transport COMMAND harness_transport_tests)

add_executable(harness_json_tests
    json_tests.cpp)

target_link_libraries(harness_json_tests PRIVATE tessera_harness)

add_test(NAME harness_json COMMAND harness_json_tests)

add_executable(harness_protocol_tests
    protocol_tests.cpp)

target_link_libraries(harness_protocol_tests PRIVATE tessera_harness)

add_test(NAME harness_protocol COMMAND harness_protocol_tests)

add_executable(harness_command_tests
    command_tests.cpp)

target_link_libraries(harness_command_tests PRIVATE tessera_harness)

add_test(NAME harness_command COMMAND harness_command_tests)

add_executable(harness_command_result_tests
    command_result_tests.cpp)

target_link_libraries(harness_command_result_tests PRIVATE tessera_harness)

add_test(NAME harness_command_result COMMAND harness_command_result_tests)
add_executable(harness_golden_tests
    golden_bytes_tests.cpp)

target_link_libraries(harness_golden_tests PRIVATE tessera_harness)

add_test(NAME harness_golden COMMAND harness_golden_tests)

add_executable(harness_stdio_transport_tests
    stdio_transport_tests.cpp)

target_link_libraries(harness_stdio_transport_tests PRIVATE tessera_harness)

add_test(NAME harness_stdio_transport COMMAND harness_stdio_transport_tests)

# POSIX-only: the production stream always talks to the process's STDIN_FILENO/STDOUT_FILENO, and
# the test drives it by pointing those descriptors at pipes with dup2(2). That has no Windows
# equivalent without a console or named pipe, so the existing fake-stream suite above stays the
# Windows coverage and this target is not configured there.
if (UNIX)
    add_executable(harness_stdio_transport_posix_tests
        stdio_transport_posix_tests.cpp)

    target_link_libraries(harness_stdio_transport_posix_tests PRIVATE tessera_harness)

    add_test(NAME harness_stdio_transport_posix COMMAND harness_stdio_transport_posix_tests)

    # The full-pipe case asserts that a write to a full pipe reports WouldBlock; with the fix
    # reverted it waits for the peer instead, so a short timeout turns that hang into a failure.
    set_tests_properties(harness_stdio_transport_posix PROPERTIES TIMEOUT 60)
endif ()

add_executable(harness_handler_tests
    harness_handler_tests.cpp)

target_link_libraries(harness_handler_tests PRIVATE tessera_harness)

add_test(NAME harness_handler COMMAND harness_handler_tests)

add_executable(harness_session_tests
    session_tests.cpp)

target_link_libraries(harness_session_tests PRIVATE tessera_harness)

add_test(NAME harness_session COMMAND harness_session_tests)

add_executable(harness_session_stream_tests
    session_stream_tests.cpp)

target_link_libraries(harness_session_stream_tests PRIVATE tessera_harness)

add_test(NAME harness_session_stream COMMAND harness_session_stream_tests)

# The CLI text seam: StringSink accumulation, StreamSink forwarding and SinkWriter's
# iostream-default rendering (`text_sink.hpp`), the byte oracle for every harness CLI test.
add_executable(harness_text_sink_tests
    text_sink_tests.cpp)

target_link_libraries(harness_text_sink_tests PRIVATE tessera_harness tessera_testing)

add_test(NAME harness_text_sink COMMAND harness_text_sink_tests)

add_executable(harness_cli_tests
    cli_tests.cpp)

target_link_libraries(harness_cli_tests PRIVATE tessera_automation_host)

target_compile_definitions(harness_cli_tests PRIVATE
    TESSERA_HARNESS_FIXTURE_SCRIPT_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/automation")

add_test(NAME harness_cli COMMAND harness_cli_tests)

# `tessera new` (issue #77, docs/guides/project-generator.md): the scaffolder's layout, its refusal
# to overwrite a non-empty directory, its two templates, and -- the assertion the design exists for
# -- byte-identical output from two runs. In process against the real filesystem, in a scratch
# directory under the build tree: no compiler, no subprocess, and no %TEMP% write (a confined
# sandbox denies one, and a failure left here stays inspectable).
add_executable(new_project_tests
    new_project_tests.cpp)

target_link_libraries(new_project_tests PRIVATE tessera_generator)

add_test(NAME new_project
    COMMAND new_project_tests ${CMAKE_CURRENT_BINARY_DIR}/new_project_tests-work)

# Issue #1062: the `settings` template compiles through the codegen CLI (library staged as CMake
# does). Skipped when cross-compiling, where the CLI is not a host tool.
if (NOT CMAKE_CROSSCOMPILING AND TARGET tessera_codegen_cli)
    add_executable(new_project_compile_tests
        new_project_compile_tests.cpp)
    target_link_libraries(new_project_compile_tests PRIVATE tessera_generator)
    add_dependencies(new_project_compile_tests tessera_codegen_cli)
    add_test(NAME new_project_compile
        COMMAND new_project_compile_tests ${CMAKE_CURRENT_BINARY_DIR}/new_project_compile_tests-work
                $<TARGET_FILE:tessera_codegen_cli> ${PROJECT_SOURCE_DIR}/packages)
endif ()

# Test-only fake HAL and the script runner/fake-HAL suites. `tessera_harness_testing` is built only
# for tests: no shipping target links it, and `fake_hal.hpp` states that in its first paragraph.
add_library(tessera_harness_testing STATIC
    fake_hal.cpp)

target_include_directories(tessera_harness_testing PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(tessera_harness_testing PUBLIC tessera_harness)

# `hal::Window` keeps one out-of-line default (`wait_for_events`) in the platform HAL target; the
# fake overrides it, but the base class's key function still has to resolve for a derived double.
target_link_libraries(tessera_harness_testing PUBLIC tessera_hal_window)

target_compile_features(tessera_harness_testing PUBLIC cxx_std_23)

add_executable(harness_fake_hal_tests
    fake_hal_tests.cpp)

target_link_libraries(harness_fake_hal_tests PRIVATE tessera_harness_testing)

add_test(NAME harness_fake_hal COMMAND harness_fake_hal_tests)

# glass-v1.md section 6 with a fake HAL: the `window-backdrop` resolution table for every platform
# row and the `@media (window-backdrop: none)` fallback a stylesheet uses when no material is
# offered. No window, compositor or GPU is created.
add_executable(harness_window_backdrop_tests
    backdrop_tests.cpp)

target_link_libraries(harness_window_backdrop_tests PRIVATE
    tessera_harness_testing
    tessera_hal_window
    tessera_style)

add_test(NAME harness_window_backdrop COMMAND harness_window_backdrop_tests)

add_executable(harness_script_tests
    script_tests.cpp)

target_link_libraries(harness_script_tests PRIVATE tessera_harness)

add_test(NAME harness_script COMMAND harness_script_tests)

add_executable(harness_script_runner_tests
    script_runner_tests.cpp)

target_link_libraries(harness_script_runner_tests PRIVATE tessera_harness_testing)

add_test(NAME harness_script_runner COMMAND harness_script_runner_tests)

# The wired lane (docs/specs/headless-automation-v1.md sections 6.8-6.9): the concrete host over a
# real AppHost scene, its failure paths, the opt-in diagnostics cost, and the promoted CLI. These
# link the engine-side target; the protocol-only suites above stay engine-free.
set(TESSERA_HARNESS_FIXTURE_SCRIPTS "${PROJECT_SOURCE_DIR}/tests/fixtures/automation")

add_executable(harness_engine_host_tests
    engine_host_tests.cpp)

target_link_libraries(harness_engine_host_tests PRIVATE tessera_automation_host)

add_test(NAME harness_engine_host COMMAND harness_engine_host_tests)

add_executable(harness_engine_host_failure_tests
    engine_host_failure_tests.cpp)

target_link_libraries(harness_engine_host_failure_tests PRIVATE tessera_automation_host)

add_test(NAME harness_engine_host_failure COMMAND harness_engine_host_failure_tests)

add_executable(harness_engine_host_items_tests
    engine_host_items_tests.cpp)

target_link_libraries(harness_engine_host_items_tests PRIVATE tessera_automation_host)

add_test(NAME harness_engine_host_items COMMAND harness_engine_host_items_tests)

# `scrollIntoView` over an unrealized virtual item (docs/specs/headless-automation-v1.md section
# 6.8): the manifest scene's live collections, index targeting, alignment offsets, grid rows, the
# typed failures, and the unchanged node-targeting form.
add_executable(harness_scroll_into_view_tests
    scroll_into_view_tests.cpp)

target_link_libraries(harness_scroll_into_view_tests PRIVATE tessera_automation_host)

add_test(NAME harness_scroll_into_view COMMAND harness_scroll_into_view_tests)

add_executable(harness_diagnostics_cost_tests
    diagnostics_cost_tests.cpp)

target_link_libraries(harness_diagnostics_cost_tests PRIVATE tessera_automation_host)

add_test(NAME harness_diagnostics_cost COMMAND harness_diagnostics_cost_tests)

add_executable(harness_tick_budget_tests
    tick_budget_tests.cpp)

target_link_libraries(harness_tick_budget_tests PRIVATE tessera_harness tessera_runtime)

add_test(NAME harness_tick_budget COMMAND harness_tick_budget_tests)

add_executable(harness_cli_integration_tests
    cli_integration_tests.cpp)

target_link_libraries(harness_cli_integration_tests PRIVATE tessera_automation_host)

target_compile_definitions(harness_cli_integration_tests PRIVATE
    TESSERA_HARNESS_FIXTURE_SCRIPT_DIR="${TESSERA_HARNESS_FIXTURE_SCRIPTS}")

add_test(NAME harness_cli_integration COMMAND harness_cli_integration_tests)

add_executable(harness_serve_tests
    serve_tests.cpp)

target_link_libraries(harness_serve_tests PRIVATE tessera_harness)

add_test(NAME harness_serve COMMAND harness_serve_tests)

add_executable(harness_latency_audit_tests
    latency_audit_tests.cpp)

target_link_libraries(harness_latency_audit_tests PRIVATE tessera_automation_host)

target_compile_definitions(harness_latency_audit_tests PRIVATE
    TESSERA_HARNESS_FIXTURE_SCRIPT_DIR="${TESSERA_HARNESS_FIXTURE_SCRIPTS}")

add_test(NAME harness_latency_audit COMMAND harness_latency_audit_tests)

add_executable(harness_frame_check_tests
    frame_check_tests.cpp)

target_link_libraries(harness_frame_check_tests PRIVATE tessera_harness_image)

add_test(NAME harness_frame_check COMMAND harness_frame_check_tests)

add_executable(harness_app_config_tests
    app_config_tests.cpp)

target_link_libraries(harness_app_config_tests PRIVATE tessera_automation_host)

target_compile_definitions(harness_app_config_tests PRIVATE
    TESSERA_HARNESS_FIXTURE_SCRIPT_DIR="${TESSERA_HARNESS_FIXTURE_SCRIPTS}")

add_test(NAME harness_app_config COMMAND harness_app_config_tests)

add_executable(harness_cli_app_scene_tests
    cli_app_scene_tests.cpp)

target_link_libraries(harness_cli_app_scene_tests PRIVATE tessera_automation_host)

target_compile_definitions(harness_cli_app_scene_tests PRIVATE
    TESSERA_HARNESS_FIXTURE_SCRIPT_DIR="${TESSERA_HARNESS_FIXTURE_SCRIPTS}")

add_test(NAME harness_cli_app_scene COMMAND harness_cli_app_scene_tests)

# CutoutInfo (#222): defaults, fake injection, the kMaxCutouts cap, SafeAreaChanged coalescing and
# the metrics dump. It includes the private event ring header to test the platform coalescing.
add_executable(cutout_tests
    cutout_tests.cpp)

target_link_libraries(cutout_tests PRIVATE tessera_harness_testing)

target_include_directories(cutout_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/hal/window)

add_test(NAME cutout COMMAND cutout_tests)

# Synthetic display scripts (docs/specs/os-events-v1.md section 12, ADR-023 rule 8): the resize/DPI
# storm, display hotplug, scale change and refresh-rate change, plus the documented fallbacks, the
# "unknown event is ignored" rule and a deterministic replay. Deterministic and OS-free: it drives
# the fake window's `poll_events` seam, which is the same one a platform backend fills, so the same
# script runs on the Windows and Linux gating lanes.
add_executable(os_event_display_tests
    os_event_display_tests.cpp)

target_link_libraries(os_event_display_tests PRIVATE tessera_harness_testing)

add_test(NAME os_event_display COMMAND os_event_display_tests)

# SafeArea inset arithmetic (#223, docs/specs/safe-area-v1.md): edges, sources, minimum, start/end
# under RTL, cutout and hinge insets, and the notched, gesture-navigation, keyboard and book-mode
# metrics, all with the fake window.
add_executable(safe_area_tests
    safe_area_tests.cpp)

target_link_libraries(safe_area_tests PRIVATE tessera_harness_testing)

target_include_directories(safe_area_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/hal/window)

add_test(NAME safe_area COMMAND safe_area_tests)

# Full-screen and caption regions on the fake window (#232): the request/refusal paths, the metrics
# the engine reads, and the region list a framework title bar publishes. Pure CPU: no OS window.
add_executable(window_fullscreen_fake_tests
    window_fullscreen_fake_tests.cpp)

target_link_libraries(window_fullscreen_fake_tests PRIVATE tessera_harness_testing)

add_test(NAME window_fullscreen_fake COMMAND window_fullscreen_fake_tests)

# Pointer capture on the fake window (issue #1096): the set_pointer_capture / supports round trip,
# the refused path and the HAL default. Pure CPU: no OS window.
add_executable(window_pointer_capture_fake_tests
    window_pointer_capture_fake_tests.cpp)

target_link_libraries(window_pointer_capture_fake_tests PRIVATE tessera_harness_testing)

add_test(NAME window_pointer_capture_fake COMMAND window_pointer_capture_fake_tests)

# Pointer shapes on the fake window (issue #191, window-chrome-v1.md section 8.5): the set_cursor /
# supports_cursor round trip, the refused path, the app's change-only request and its one-shot
# diagnostic, and the metrics dump line. Pure CPU: no OS window.
add_executable(window_cursor_fake_tests
    window_cursor_fake_tests.cpp
    # The app's cursor mapping and diagnostic are one small TU with no window or GPU dependency; it
    # is compiled in here instead of linking the whole Vulkan-backed `tessera_app_window`.
    ${PROJECT_SOURCE_DIR}/src/app/window_cursor.cpp)

target_include_directories(window_cursor_fake_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)

target_link_libraries(window_cursor_fake_tests PRIVATE
    tessera_harness_testing
    tessera_style)

add_test(NAME window_cursor_fake COMMAND window_cursor_fake_tests)

# The IME anchor (issue #1053): the focused text field's caret rect reaches Window::set_text_input_rect
# on a change only. The app's helper is one small TU over the paint geometry, compiled in here.
add_executable(text_input_rect_tests
    text_input_rect_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/app/window_text_input_rect.cpp)

target_include_directories(text_input_rect_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)

target_link_libraries(text_input_rect_tests PRIVATE
    tessera_harness_testing
    tessera_paint
    tessera_scene)

add_test(NAME text_input_rect COMMAND text_input_rect_tests)

# The input method's text context (issue #1130): surrounding text and purpose published on change,
# and DeleteSurrounding applied to the focused field as one TextChange.
add_executable(text_input_surrounding_tests
    text_input_surrounding_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/app/window_text_input_surrounding.cpp)

target_include_directories(text_input_surrounding_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app)

target_link_libraries(text_input_surrounding_tests PRIVATE
    tessera_harness_testing
    tessera_scene
    tessera_text_edit)

add_test(NAME text_input_surrounding COMMAND text_input_surrounding_tests)

# The Linux appearance source's fallback paths (issue #187): the absent-bus answer (the documented
# fallback, no measurement, no event), the GTK settings.ini location under XDG_CONFIG_HOME, and a
# real settings file being the no-portal answer. Linux-only because the platform half lives in
# src/platform/linux; the portal's decoding rules are `hal_appearance`, which runs on every lane.
if (TESSERA_X11_FOUND OR TESSERA_WAYLAND_FOUND)
    add_executable(appearance_portal_tests
        appearance_portal_tests.cpp
        # The platform half is one TU; it is compiled in here instead of linking the whole HAL so
        # the test needs no X11, no window and no display.
        ${PROJECT_SOURCE_DIR}/src/platform/linux/appearance_portal.cpp
        ${PROJECT_SOURCE_DIR}/src/platform/linux/appearance_portal_gtk.cpp)

    target_include_directories(appearance_portal_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/linux)

    target_link_libraries(appearance_portal_tests PRIVATE
        tessera_dbus
        tessera_hal_window)

    add_test(NAME appearance_portal COMMAND appearance_portal_tests)
endif()
