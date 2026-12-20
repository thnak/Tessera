# SPDX-License-Identifier: MIT
#
# frame-layers: the sample for the app-facing underlay/overlay RHI hooks (ADR-146 landing 4, issue
# #1850). A window app with an animated underlay and a second overlay layer under a simple C++ UI.
# The deterministic lavapipe golden lives in the GPU tests registry (tests/gpu/CMakeLists.txt); this
# directory registers only the smoke capture, the way click-demo does.
add_executable(frame_layers
    main.cpp
    scene.cpp)
tessera_allow_allocator_override(frame_layers)

target_link_libraries(frame_layers PRIVATE
    tessera_app_window
    tessera_golden
    tessera_stb)

target_compile_definitions(frame_layers PRIVATE
    TESSERA_SAMPLE_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
    TESSERA_FRAME_LAYERS_GOLDEN="${PROJECT_SOURCE_DIR}/tests/golden/gpu/frame_layers.png")

target_compile_features(frame_layers PRIVATE cxx_std_23)

if (TESSERA_BUILD_TESTS)
    # This directory is added before the root registers ctest, so register the smoke test here.
    enable_testing()
    add_test(NAME frame_layers_capture
        COMMAND frame_layers --capture ${CMAKE_CURRENT_BINARY_DIR}/frame_layers_capture.png)
    # No window backend: the tool prints its documented skip line and exits 0.
    set_tests_properties(frame_layers_capture PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")
endif()
