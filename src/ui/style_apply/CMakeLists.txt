# SPDX-License-Identifier: MIT

# Computed style -> scene writers: the scroll runtime inputs and the interaction properties a node
# carries (`apply_scroll_style`, `sync_interaction_style`). They read a `ComputedStyle` and write the
# scene graph; the cascade that produced the style is not linked. Their own library, below paint and
# frame, because they are style readers (keyword text, aggregate values), not paint passes.

add_library(tessera_style_apply STATIC
    interaction_style_sync.cpp
    scroll_snap_apply.cpp
    scroll_style_apply.cpp)

target_include_directories(tessera_style_apply PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_style_apply PUBLIC cxx_std_23)
target_link_libraries(tessera_style_apply PUBLIC
    tessera_scene
    tessera_style_computed)
