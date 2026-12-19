# SPDX-License-Identifier: MIT

# The glue between the cascade and the scene-side libraries. `tessera_layout`, `tessera_paint` and
# `tessera_text` read a computed style and never run the cascade, so they do not link the
# stylesheet; what has to ask a `SceneStyleTree` for a style lives here, above both: the paint
# pass's default `StyleProvider`, the scroll-style sync walk and the layout settle loop's container
# registration. Link this from a host, a tool or a test that drives a stylesheet over a scene.

add_library(tessera_scene_style STATIC
    scene_style_provider.cpp
    scroll_style_sync.cpp
    settle_style.cpp)

target_include_directories(tessera_scene_style PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_scene_style PUBLIC cxx_std_23)
target_link_libraries(tessera_scene_style PUBLIC
    tessera_paint
    tessera_layout
    tessera_scene
    tessera_style_stylesheet)
