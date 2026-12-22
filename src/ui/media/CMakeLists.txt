# SPDX-License-Identifier: MIT
#
# Media playback components (docs/specs/media-components-v1.md; issue #1793): the `MediaProvider`
# seam, the deterministic `FakeMediaProvider`, the `MediaResourceGovernor` preload policy and the
# `MediaPlayer` component state machine (Video / AudioPlayer props, preload, streaming controls,
# live window, events and chrome-part observation). No OS media stack, no codec, no network.
add_library(tessera_media STATIC
    media_audio.cpp
    media_fake.cpp
    media_fake_decoder.cpp
    media_frame.cpp
    media_governor.cpp
    media_player.cpp
    media_player_chrome.cpp
    media_player_lifecycle.cpp
    media_player_open.cpp
    media_player_output.cpp
    media_player_tick.cpp
    media_registry.cpp
    media_service.cpp)

target_include_directories(tessera_media PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_media PUBLIC cxx_std_23)

target_link_libraries(tessera_media
    PUBLIC tessera_runtime tessera_diagnostics)

add_subdirectory(platform)
add_subdirectory(view)
