# SPDX-License-Identifier: MIT

# `tessera_identity` (ADR-127, docs/specs/app-identity-v1.md): validates the app identity of
# tessera.json and generates the per-platform files from it (Windows resource script, manifest and
# .ico; Linux .desktop and icon theme entries; web manifest and favicon; Android manifest and
# mipmaps; macOS Info.plist and .icns; the C++ names header).
#
# Two libraries so a text-only consumer (the `tessera new` scaffolder) links no rasterizer: the
# core is JSON, string rules and file text; the full library adds the SVG rendering through the
# engine's vector path seam and the driver that writes files.
add_library(tessera_app_identity_core STATIC
    src/app_identity.cpp
    src/app_identity_rules.cpp
    src/default_icon.cpp
    src/emit_common.cpp
    src/emit_linux.cpp
    src/emit_mobile.cpp
    src/emit_windows.cpp
    src/icon_probe.cpp)

target_include_directories(tessera_app_identity_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(tessera_app_identity_core PUBLIC cxx_std_23)
target_link_libraries(tessera_app_identity_core PUBLIC tessera_harness)

# The driver and the CLI are build-host tools: a Wasm build has nothing to run them with.
if (NOT EMSCRIPTEN)
    add_library(tessera_app_identity STATIC
        src/icon_render.cpp
        src/identity_driver.cpp)

    target_compile_features(tessera_app_identity PUBLIC cxx_std_23)
    target_link_libraries(tessera_app_identity PUBLIC
        tessera_app_identity_core
        tessera_harness_image
        tessera_path)

    add_executable(tessera_identity_cli src/main.cpp)
    target_link_libraries(tessera_identity_cli PRIVATE tessera_app_identity)
    set_target_properties(tessera_identity_cli PROPERTIES OUTPUT_NAME tessera_identity)
endif()

set(TESSERA_IDENTITY_GOLDEN_DIR "${PROJECT_SOURCE_DIR}/tests/golden/identity")

if (TESSERA_BUILD_TESTS)
    enable_testing()

    add_executable(identity_core_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/identity_core_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/identity_emit_tests.cpp)
    target_link_libraries(identity_core_tests PRIVATE tessera_app_identity_core)
    target_compile_definitions(identity_core_tests PRIVATE
        TESSERA_IDENTITY_GOLDEN_DIR="${TESSERA_IDENTITY_GOLDEN_DIR}")
    add_test(NAME identity_core
        COMMAND identity_core_tests ${CMAKE_CURRENT_BINARY_DIR}/identity_core_tests-work)

    if (NOT EMSCRIPTEN)
        # Renders the default mark and runs the whole driver; skips the pixel checks, and says so,
        # in a build without the ThorVG-backed rasterizer (the Windows lane pins it OFF).
        add_executable(identity_driver_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/identity_driver_tests.cpp)
        target_link_libraries(identity_driver_tests PRIVATE tessera_app_identity)
        target_compile_definitions(identity_driver_tests PRIVATE
            TESSERA_IDENTITY_GOLDEN_DIR="${TESSERA_IDENTITY_GOLDEN_DIR}")
        add_test(NAME identity_driver
            COMMAND identity_driver_tests ${CMAKE_CURRENT_BINARY_DIR}/identity_driver_tests-work)

        # The CLI contract: the exit code and the named diagnostic on stderr.
        set(TESSERA_IDENTITY_FIXTURE_DIR "${PROJECT_SOURCE_DIR}/tests/fixtures/identity")
        add_test(NAME identity_cli_ok
            COMMAND tessera_identity_cli check --project ${TESSERA_IDENTITY_FIXTURE_DIR}/ok)
        add_test(NAME identity_cli_bad_id
            COMMAND tessera_identity_cli check --project ${TESSERA_IDENTITY_FIXTURE_DIR}/bad-id)
        set_tests_properties(identity_cli_bad_id PROPERTIES
            PASS_REGULAR_EXPRESSION "error TESSERA_APP_ID_INVALID: app.id: ")
    endif()
endif()
