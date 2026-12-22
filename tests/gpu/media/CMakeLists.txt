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

tessera_add_test_executable(media_network_tests TEST media_network
    SOURCES media_network_tests.cpp
    LIBS tessera_media_test_support tessera_appfw_media)
target_include_directories(media_network_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
set_tests_properties(media_network PROPERTIES
    SKIP_REGULAR_EXPRESSION "media_network: skipped")

# Audible, at 2% volume, and in real time: alone, so a busy machine does not starve it.
tessera_add_test_executable(media_playback_tests TEST media_playback
    SOURCES media_playback_tests.cpp
    LIBS tessera_media_test_support tessera_diagnostics)
set_tests_properties(media_playback PROPERTIES
    SKIP_REGULAR_EXPRESSION "media_playback: skipped"
    RUN_SERIAL TRUE)
