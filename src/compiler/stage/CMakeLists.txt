# SPDX-License-Identifier: MIT

# The compiler side of Stage (ADR-126 slice 1): the evaluator hookup. IR Stage nodes become a
# stage::ElementNode tree, with the constants of the clock free subtrees computed by the IR
# evaluator. Generated C++ builds the same tree from its own members, and both go through
# stage::build_stage (one runtime). The frame-expression compiler itself lives in tessera_ir
# (frame_compile.hpp) so codegen, which links only the IR, shares it.
add_library(tessera_stage_eval STATIC
    src/element_tree.cpp)
target_include_directories(tessera_stage_eval PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_compile_features(tessera_stage_eval PUBLIC cxx_std_23)
target_link_libraries(tessera_stage_eval PUBLIC tessera_ir_eval tessera_stage tessera_ir)
