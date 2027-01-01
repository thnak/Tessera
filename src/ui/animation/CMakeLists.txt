# SPDX-License-Identifier: MIT

# The easing curves: pure math with no style dependency, so a consumer that only evaluates a curve
# (the chart tween) does not link the cascade through tessera_animation.
add_library(tessera_easing STATIC
    easing.cpp
    easing_linear.cpp)
target_include_directories(tessera_easing PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_easing PUBLIC cxx_std_23)

add_library(tessera_animation STATIC
    animated_scalar.cpp
    animation_range.cpp
    clip_path_interpolation.cpp
    dash_array_interpolation.cpp
    path_data_interpolation.cpp
    keyframe_text.cpp
    keyframes.cpp
    keyframes_paint.cpp
    gradient_interpolation.cpp
    layer_geometry_interpolation.cpp
    motion_path.cpp
    paint_typed.cpp
    paint_format.cpp
    property_dirty.cpp
    runtime.cpp
    runtime_names.cpp
    runtime_events.cpp
    runtime_scroll.cpp
    runtime_tick.cpp
    scroll_timeline.cpp
    view_timeline.cpp
    shadow_interpolation.cpp
    spring.cpp
    spring_runtime.cpp
    style_overlay.cpp
    timeline.cpp
    timeline_player.cpp
    transform_interpolation.cpp
    transform_typed.cpp
    transition.cpp
    animation_shorthand.cpp
    animation_start.cpp
    composition.cpp
    animation_style.cpp
    style_bridge.cpp
    style_bridge_inherit.cpp
    style_bridge_visibility.cpp
    transition_runtime.cpp
    shared_element.cpp
    shared_element_capture.cpp
    view_transition.cpp
    view_transition_effects.cpp)

target_include_directories(tessera_animation PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

# Never the cascade: sampling, the runtime and the style bridges read and write a ComputedStyle and
# parse values (values, colour, var, assign), but build no cascade. The one piece that runs the
# cascade over a sheet (the `::view-transition-*` resolver) is `tessera_animation_style`.
target_link_libraries(tessera_animation PUBLIC
    tessera_easing
    tessera_value
    tessera_style_computed
    tessera_style_assign
    tessera_style_values
    tessera_style_color
    tessera_style_var)

target_compile_features(tessera_animation PUBLIC cxx_std_23)

add_library(tessera_animation_loop STATIC
    loop_bridge.cpp)

target_include_directories(tessera_animation_loop PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_animation_loop PUBLIC tessera_animation tessera_runtime)

target_compile_features(tessera_animation_loop PUBLIC cxx_std_23)

# Scene/paint host for TimelinePlayer + MotionPath figures. Separate from tessera_animation so
# the pure timeline core keeps no scene or paint dependency, like tessera_chart_host.
add_library(tessera_motion_figure_host STATIC
    motion_figure_host.cpp)

target_include_directories(tessera_motion_figure_host PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_motion_figure_host PUBLIC
    tessera_animation tessera_paint tessera_scene)

target_compile_features(tessera_motion_figure_host PUBLIC cxx_std_23)
