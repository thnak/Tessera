# SPDX-License-Identifier: MIT

# Manual measurements of the GPU-less paths that a render-thread decision needs (issue #1855).
# They are tools, not CTest tests: no golden or budget depends on their wall times.
add_executable(stage_tier0_measure stage_tier0_measure.cpp)
target_link_libraries(stage_tier0_measure PRIVATE tessera_stage)
target_compile_features(stage_tier0_measure PRIVATE cxx_std_23)
