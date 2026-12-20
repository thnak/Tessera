# SPDX-License-Identifier: MIT

# The frame graph above the RHI (ADR-146, issue #1854): pass/resource model, compiler and plan
# cache. It links the RHI public surface only (value types); no backend header is included.
add_library(tessera_frame_graph STATIC
    frame_graph.cpp
    compiled_frame_graph.cpp
    render_pass_grouping.cpp
    frame_graph_plan_cache.cpp
    frame_graph_executor.cpp
    frame_graph_diagnostics.cpp)

target_include_directories(tessera_frame_graph PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_frame_graph PUBLIC tessera_rhi tessera_diagnostics)

target_compile_features(tessera_frame_graph PUBLIC cxx_std_23)
