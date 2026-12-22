# SPDX-License-Identifier: MIT
#
# Playback on Windows with real codecs (issue #1303). The clips are written at test time by the
# system's encoders, never committed; without them, or without an audio device, the tests skip.
add_library(tessera_media_test_support STATIC
    playback_support.cpp
    test_clip.cpp)
target_include_directories(tessera_media_test_support PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/src/platform/windows/media)
target_compile_features(tessera_media_test_support PUBLIC cxx_std_23)
target_link_libraries(tessera_media_test_support PUBLIC tessera_media_platform)

add_executable(make_test_clip make_test_clip.cpp)
target_link_libraries(make_test_clip PRIVATE tessera_media_test_support)

tessera_add_test_executable(media_foundation_decode_tests TEST media_foundation_decode
    SOURCES media_foundation_decode_tests.cpp
    LIBS tessera_media_test_support)
set_tests_properties(media_foundation_decode PROPERTIES
    SKIP_REGULAR_EXPRESSION "media_foundation: skipped")

tessera_add_test_executable(media_rotation_tests TEST media_rotation
    SOURCES media_rotation_tests.cpp
    LIBS tessera_media_test_support)
set_tests_properties(media_rotation PROPERTIES
    SKIP_REGULAR_EXPRESSION "media_rotation: skipped")

tessera_add_test_executable(media_deep_tests TEST media_deep
    SOURCES media_deep_tests.cpp
    LIBS tessera_media_test_support)
set_tests_properties(media_deep PROPERTIES
    SKIP_REGULAR_EXPRESSION "media_deep: skipped")

tessera_add_test_executable(media_network_tests TEST media_network
    SOURCES media_network_tests.cpp
    LIBS tessera_media_test_support tessera_appfw_media)
target_include_directories(media_network_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
set_tests_properties(media_network PROPERTIES
    SKIP_REGULAR_EXPRESSION "media_network: skipped")

# A `Video` in a window, before and after a device loss. Needs the backend's fault injection.
if (TARGET tessera_app_window AND TARGET tessera_rhi_vulkan AND TESSERA_VULKAN_TEST_HOOKS)
    tessera_add_test_executable(media_window_tests TEST media_window
        SOURCES media_window_tests.cpp
        INCLUDES
            ${PROJECT_SOURCE_DIR}/tests/gpu
            ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/src
            ${PROJECT_SOURCE_DIR}/third_party/volk
            ${PROJECT_SOURCE_DIR}/third_party/vma
        LIBS tessera_media_test_support tessera_app_window tessera_media_view tessera_rhi_vulkan)
    target_compile_definitions(media_window_tests PRIVATE
        VK_NO_PROTOTYPES
        VK_USE_PLATFORM_WIN32_KHR
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    set_tests_properties(media_window PROPERTIES
        SKIP_REGULAR_EXPRESSION "media_window: skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]"
        RUN_SERIAL TRUE)
endif()

# The sample end to end: a window, clicks on the controls and the counters.
if (TARGET media_player_demo)
    add_test(NAME media_player_demo_clip
        COMMAND make_test_clip ${CMAKE_CURRENT_BINARY_DIR}/media_player_demo.mp4 4 640 360)
    add_test(NAME media_player_demo_auto
        COMMAND media_player_demo --auto ${CMAKE_CURRENT_BINARY_DIR}/media_player_demo.mp4
                --volume 0.02)
    set_tests_properties(media_player_demo_clip PROPERTIES FIXTURES_SETUP media_player_demo_clip)
    set_tests_properties(media_player_demo_auto PROPERTIES
        FIXTURES_REQUIRED media_player_demo_clip
        SKIP_REGULAR_EXPRESSION "skipped"
        RUN_SERIAL TRUE)
endif()

# Audible, at 2% volume, and in real time: alone, so a busy machine does not starve it.
tessera_add_test_executable(media_playback_tests TEST media_playback
    SOURCES media_playback_tests.cpp
    LIBS tessera_media_test_support tessera_diagnostics)
set_tests_properties(media_playback PROPERTIES
    SKIP_REGULAR_EXPRESSION "media_playback: skipped"
    RUN_SERIAL TRUE)
