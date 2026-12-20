# SPDX-License-Identifier: MIT
#
# game_loop: the fixed-step external-loop sample (issue #1852). The app owns the loop, waits on the
# platform wake and input fd, services its own simulation between frames, and asks the host for one
# bounded iteration with `run_once`. The smoke mode runs headless under Xvfb like the other window
# samples and skips with a line when there is no presentation surface.
add_executable(game_loop
    main.cpp
    scene.cpp)
tessera_allow_allocator_override(game_loop)

target_link_libraries(game_loop PRIVATE
    tessera_app_window)

target_compile_definitions(game_loop PRIVATE
    TESSERA_SAMPLE_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")

target_compile_features(game_loop PRIVATE cxx_std_23)

if (TESSERA_BUILD_TESTS)
    # This directory is added before the root registers ctest, so register the smoke test here.
    enable_testing()
    add_test(NAME game_loop_smoke COMMAND game_loop --smoke)
    # No window backend or presentation surface: the sample prints its documented skip line.
    set_tests_properties(game_loop_smoke PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")
endif()
