# SPDX-License-Identifier: MIT

# Headless automation harness: the JSON-lines protocol codec and its command/result model
# (`docs/specs/headless-automation-v1.md`). The slice owns its targets here so parallel slices
# never edit the root subdirectory list at the same time.
#
# Leaf library: strict JSON-lines framing (UTF-8, bounded line length, CRLF tolerance, EOF), the
# line transport seam with an in-process implementation, the versioned request/response envelope,
# and the snapshot/action/trace/audit command model. It links nothing from the project so the
# harness binary, tests, and any in-process embedding can share the same bytes.
add_library(tessera_harness STATIC
    artifact_sink.cpp
    command.cpp
    command_args.cpp
    command_custom.cpp
    command_result.cpp
    harness_handler.cpp
    in_process_transport.cpp
    json_parse.cpp
    json_string.cpp
    json_value.cpp
    json_write.cpp
    latency_audit.cpp
    line_framing.cpp
    protocol.cpp
    script.cpp
    script_assert.cpp
    script_runner.cpp
    script_step.cpp
    serve.cpp
    session.cpp
    stdio_transport.cpp
    utf8.cpp)

target_include_directories(tessera_harness PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_harness PUBLIC cxx_std_23)

# `tessera new` (issue #77, docs/guides/project-generator.md): the project scaffolder. It is a pure
# text generator plus one directory write -- no engine target, no network, no subprocess -- so it is
# its own small library rather than part of the automation host. That keeps the scaffold testable
# without linking the engine and makes the "it downloads nothing" claim a link-graph fact.
add_library(tessera_generator STATIC
    ${PROJECT_SOURCE_DIR}/tools/codegen/new_project.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/new_project_cmake.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/new_project_app_source.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/new_project_main.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/new_project_settings.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/new_project_templates.cpp)

target_include_directories(tessera_generator PUBLIC
    ${PROJECT_SOURCE_DIR}/tools/codegen)

# The default display name, icon and JSON escape of the app identity (ADR-130): text and string
# rules only, so the scaffolder still links no engine target and no rasterizer.
target_link_libraries(tessera_generator PUBLIC tessera_app_identity_core)

target_compile_features(tessera_generator PUBLIC cxx_std_23)

# The engine side of the lane: the concrete AutomationHost over a live AppHost scene, the
# deterministic fixture scene the CLI runs scripts against, and the promoted `tessera` CLI. It is a
# separate target because tessera_harness deliberately links no engine target; the driver may link
# whatever the host needs.
add_library(tessera_automation_host STATIC
    cli.cpp
    cli_script.cpp
    cli_frame.cpp
    headless_serve.cpp
    engine_host.cpp
    engine_host_custom.cpp
    engine_host_diagnostics.cpp
    engine_host_items.cpp
    engine_host_snapshot.cpp
    fixture_scene.cpp
    manifest_loader.cpp
    manifest_scene.cpp
    manifest_virtual.cpp)

target_include_directories(tessera_automation_host PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_automation_host PUBLIC
    tessera_app
    tessera_automation
    # The scene -> snapshot walk (issue #166): the harness and the design-time preview share it.
    tessera_automation_scene
    tessera_diagnostics
    # Custom-element headless protocol (`custom`/`assertCustom`, issue #1432): the scene bridge.
    tessera_element_scene
    # `tessera new` dispatches out of cli.cpp (issue #77).
    tessera_generator
    tessera_harness
    tessera_input_pump
    tessera_scene
    tessera_style_stylesheet
    tessera_runtime
    tessera_virtual)

target_compile_features(tessera_automation_host PUBLIC cxx_std_23)

# `tessera` CLI. Promoted out of EXCLUDE_FROM_ALL now that `--script` runs: the documented
# invocation must be buildable in the default configuration. The alias/install name stays a
# root-CMakeLists concern (Lead-owned).
add_executable(tessera_harness_cli
    cli_main.cpp)

target_link_libraries(tessera_harness_cli PRIVATE tessera_automation_host)

# Offscreen frame comparison for `--mode golden` / `--mode gpu-smoke` (slice D core). The image
# half is pure CPU (PNG codec, diff, baseline policy) and builds everywhere; the capture half needs
# the Vulkan app-window library, so it exists only where that target does.
add_library(tessera_harness_image STATIC
    frame_check.cpp
    image_compare.cpp
    image_png.cpp)

target_link_libraries(tessera_harness_image PUBLIC
    tessera_golden
    tessera_harness
    tessera_stb)

target_compile_features(tessera_harness_image PUBLIC cxx_std_23)

if (TARGET tessera_app_window)
    add_library(tessera_harness_capture STATIC
        frame_capture.cpp)

    target_link_libraries(tessera_harness_capture PUBLIC
        tessera_app_window
        tessera_harness_image
        tessera_style_stylesheet)

    target_compile_features(tessera_harness_capture PUBLIC cxx_std_23)
endif()

# The CLI's golden/gpu-smoke lanes: the image half always links; the capture half only where the
# Vulkan app-window library exists, otherwise `cli_frame.cpp` reports the lane as unavailable.
target_link_libraries(tessera_automation_host PUBLIC tessera_harness_image)
if (TARGET tessera_harness_capture)
    target_link_libraries(tessera_automation_host PUBLIC tessera_harness_capture)
    target_compile_definitions(tessera_automation_host PRIVATE
        TESSERA_HARNESS_HAS_CAPTURE=1
        TESSERA_HARNESS_DEFAULT_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
endif()
