# SPDX-License-Identifier: MIT

# Declarative flow figures (ADR-135 sample slice): spec -> compiled Timeline + MotionPaths ->
# allocation-free painter, plus a NodePaintHook host. The core target needs only animation,
# paint-sink types and text measurement; the host additionally needs complete scene nodes, so
# it stays separate like tessera_motion_figure_host.
add_library(tessera_flow_figure STATIC
    flow_figure_build.cpp
    flow_figure_labels.cpp
    flow_figure_routes.cpp
    flow_figure_paint.cpp
    flow_figure_strokes.cpp
    flow_figure_view.cpp)

target_include_directories(tessera_flow_figure PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_flow_figure PUBLIC
    tessera_animation tessera_paint tessera_text)

target_compile_features(tessera_flow_figure PUBLIC cxx_std_23)

add_library(tessera_flow_figure_host STATIC
    flow_figure_host.cpp)

target_include_directories(tessera_flow_figure_host PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_flow_figure_host PUBLIC
    tessera_flow_figure tessera_paint tessera_scene tessera_chart)

target_compile_features(tessera_flow_figure_host PUBLIC cxx_std_23)
