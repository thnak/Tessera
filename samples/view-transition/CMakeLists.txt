# SPDX-License-Identifier: MIT

# view-transition: a one-screen app whose click handler calls `startViewTransition` (ADR-151). The
# generated base `ThemeSwitch.g.hpp` is written into the build directory from ThemeSwitch.tsx by
# the CLI at build time (host only, like samples/compiler-demo).
set(_vt_sample_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_command(
    OUTPUT ${_vt_sample_gen}/ThemeSwitch.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_vt_sample_gen}
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
            --out ${_vt_sample_gen} --namespace vt_sample
            ${CMAKE_CURRENT_SOURCE_DIR}/ThemeSwitch.tsx
    DEPENDS tessera_codegen_cli ${CMAKE_CURRENT_SOURCE_DIR}/ThemeSwitch.tsx
    COMMENT "Generating the view-transition sample base"
    VERBATIM)

add_executable(view_transition_demo
    main.cpp
    ThemeSwitch.hpp
    ${_vt_sample_gen}/ThemeSwitch.g.hpp)
tessera_allow_allocator_override(view_transition_demo)

target_include_directories(view_transition_demo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${_vt_sample_gen})
target_link_libraries(view_transition_demo PRIVATE
    tessera_app_window
    tessera_scene
    tessera_animation
    tessera_stb)
target_compile_definitions(view_transition_demo PRIVATE
    TESSERA_SAMPLE_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
target_compile_features(view_transition_demo PRIVATE cxx_std_23)

if (TESSERA_BUILD_TESTS)
    enable_testing()
    # Hidden window, scripted click, deterministic clock: the exit code is the check.
    add_test(NAME view_transition_demo_auto
        COMMAND view_transition_demo --auto ${CMAKE_CURRENT_BINARY_DIR})
    # No window backend or Vulkan device: the tool prints its documented skip line and exits 0.
    set_tests_properties(view_transition_demo_auto PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")
endif()
