# SPDX-License-Identifier: MIT

add_library(tessera_frame STATIC
    frame_pipeline.cpp
    frame_pipeline_paint.cpp
    # Dormant subtrees: `content-visibility` parks the children of a node (ADR-087).
    dormancy.cpp
    dormancy_shape.cpp
    animation_events.cpp
    # The style-to-scene sync half of FramePipeline (issue #735, slice B): the whole-tree walk and
    # the scoped walk that visits only the restyled subtrees. Split out of frame_pipeline.cpp,
    # which is at its size limit.
    # The root-scroller timeline producer and the spring tick half (issue #1721 slice 2), split
    # for the same reason.
    frame_scroll_timeline.cpp
    frame_view_timeline.cpp
    frame_pipeline_springs.cpp
    frame_style_sync.cpp
    interpolation.cpp
    # Composes sampled transform-family values with the static ones, and damages what they move.
    transform_basis.cpp
    frame_motion_damage.cpp
    svg_paint_sample.cpp
    paint_sample_detail.cpp
    # Position (FLIP) layout animation: the observer and the pipeline's first-sample half.
    layout_motion.cpp
    layout_motion_size.cpp
    frame_layout_motion.cpp
    paint_view.cpp)

target_include_directories(tessera_frame PUBLIC
    ${PROJECT_SOURCE_DIR}/include)
# `frame_pipeline.cpp` reads the paint pass's shadow reach for interpolated damage (issue
# #1731) and `interpolation.cpp` blends shadow lists with the animation interpolator; both
# libraries' internal headers are their own, so those helpers are included from there.
target_include_directories(tessera_frame PRIVATE
    ${PROJECT_SOURCE_DIR}/src/ui/paint
    ${PROJECT_SOURCE_DIR}/src/ui/animation)

target_link_libraries(tessera_frame PUBLIC
    tessera_animation_loop
    tessera_layout
    tessera_paint
    tessera_style_apply
    tessera_style_transform
    tessera_scene
    tessera_damage)
target_link_libraries(tessera_frame PRIVATE tessera_diagnostics)

target_compile_features(tessera_frame PUBLIC cxx_std_23)

# The view-transition host (issue #1810): joins the UI-side ViewTransitionController to the GPU
# compositor. Its own library so tessera_frame keeps no rendering dependency.
add_library(tessera_view_transition_host STATIC
    view_transition_host.cpp)

target_include_directories(tessera_view_transition_host PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_view_transition_host PUBLIC
    tessera_animation
    tessera_gpu
    tessera_diagnostics)

target_compile_features(tessera_view_transition_host PUBLIC cxx_std_23)
