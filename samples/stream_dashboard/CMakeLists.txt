# SPDX-License-Identifier: MIT

# The streaming dashboard sample (issue #184): a renderer-agnostic scene + scripted load. The CPU
# paint goldens and the allocation proof in tests/gpu link it; the CLI drives it for frame-budget
# numbers on a real machine. It needs no GPU, so it builds on every lane.
add_library(tessera_stream_dashboard STATIC stream_dashboard.cpp)
target_include_directories(tessera_stream_dashboard PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tessera_stream_dashboard PUBLIC tessera_paint tessera_damage)
target_compile_features(tessera_stream_dashboard PUBLIC cxx_std_23)

add_executable(stream_dashboard main.cpp)
target_include_directories(stream_dashboard PRIVATE ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
target_link_libraries(stream_dashboard PRIVATE tessera_stream_dashboard tessera_software
    tessera_diagnostics tessera_stb)

# The same dashboard on ChartSurface + ChartSurfaceHost (issues #1111, #1117). Needs an RHI device
# and a path rasterizer, so it is a separate library; its lavapipe goldens are
# tests/gpu/hosted_dashboard_golden_tests.cpp (registered in src/ui/chart/CMakeLists.txt).
add_library(tessera_stream_dashboard_hosted STATIC hosted_dashboard.cpp)
target_include_directories(tessera_stream_dashboard_hosted PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tessera_stream_dashboard_hosted PUBLIC
    tessera_stream_dashboard tessera_chart tessera_chart_host tessera_paint tessera_path)
