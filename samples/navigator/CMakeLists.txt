# SPDX-License-Identifier: MIT

# navigator: a two-screen TSX app whose routes slide through `<Navigator>` (ADR-152). The generated
# base `App.g.hpp` is written into the build directory from App.tsx by the CLI at build time (host
# only, like samples/view-transition).
set(_nav_sample_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_command(
    OUTPUT ${_nav_sample_gen}/App.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_nav_sample_gen}
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
            --out ${_nav_sample_gen} --namespace nav_sample
            ${CMAKE_CURRENT_SOURCE_DIR}/App.tsx
    DEPENDS tessera_codegen_cli ${CMAKE_CURRENT_SOURCE_DIR}/App.tsx
    COMMENT "Generating the navigator sample base"
    VERBATIM)

add_executable(navigator_demo
    main.cpp
    navigator_harness.cpp
    navigator_harness.hpp
    scripted_runs.cpp
    scripted_runs.hpp
    App.hpp
    ${_nav_sample_gen}/App.g.hpp)
tessera_allow_allocator_override(navigator_demo)

target_include_directories(navigator_demo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${_nav_sample_gen})
target_link_libraries(navigator_demo PRIVATE
    tessera_app_window
    tessera_appfw_core
    tessera_appfw_navigation
    tessera_scene
    tessera_animation
    tessera_stb)
target_compile_definitions(navigator_demo PRIVATE
    TESSERA_SAMPLE_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
target_compile_features(navigator_demo PRIVATE cxx_std_23)

if (TESSERA_BUILD_TESTS)
    enable_testing()
    # Hidden window, scripted clicks, deterministic clock: the exit code is the check.
    add_test(NAME navigator_demo_auto
        COMMAND navigator_demo --auto ${CMAKE_CURRENT_BINARY_DIR})
    # No window backend or Vulkan device: the tool prints its documented skip line and exits 0.
    set_tests_properties(navigator_demo_auto PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")
endif()
