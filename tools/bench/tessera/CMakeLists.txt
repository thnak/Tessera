# SPDX-License-Identifier: MIT

# Tessera twins of the Qt Quick reference apps in tools/bench/qt (docs/design/benchmark-vs-qt.md):
# the same scenes, flags and one-line JSON report. They need a presentation surface, so they are
# built with the other windowed samples (TESSERA_BUILD_POC) and never registered with ctest.
foreach (_scenario hello list1000)
    add_executable(tessera_bench_${_scenario} ${_scenario}/main.cpp bench_common.hpp)
    target_link_libraries(tessera_bench_${_scenario} PRIVATE tessera_app_window tessera_scene
        tessera_style_stylesheet)
    target_compile_definitions(tessera_bench_${_scenario} PRIVATE
        TESSERA_BENCH_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_compile_features(tessera_bench_${_scenario} PRIVATE cxx_std_23)
endforeach ()
