# SPDX-License-Identifier: MIT
#
# The scene half of the media components (docs/design/media-engine/runtime.md): the `MediaHost` a
# window lends to its scene, and the `MediaBinding` a generated component owns per `Video` or
# `AudioPlayer` (surface, poster, library chrome, events). A target of its own so the player and
# the providers stay free of the scene and the renderer.
add_library(tessera_media_view STATIC
    media_binding.cpp
    media_binding_events.cpp
    media_binding_props.cpp
    media_chrome.cpp
    media_chrome_sync.cpp
    media_host.cpp
    media_surface.cpp)

target_include_directories(tessera_media_view PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_media_view PUBLIC cxx_std_23)

target_link_libraries(tessera_media_view
    PUBLIC tessera_media tessera_behavior tessera_paint tessera_scene)
