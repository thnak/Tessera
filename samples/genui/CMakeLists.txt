# SPDX-License-Identifier: MIT

# The generative-UI sandbox sample (ADR-122, issue #1566): model-written TSX evaluated in process.
# GPU-free, so it builds on every lane; it links the opt-in `tessera_genui` static library.
add_executable(genui_sample main.cpp)
target_link_libraries(genui_sample PRIVATE tessera_genui)
target_compile_features(genui_sample PRIVATE cxx_std_23)
