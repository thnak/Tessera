# SPDX-License-Identifier: MIT

# Data grid models (ADR-109, docs/specs/components/DataGrid.md): page arithmetic, sort state, row
# selection by stable id, column sizing and keyboard row movement. Pure C++, no scene, no GPU.
add_library(tessera_data_grid STATIC
    column_sizing.cpp
    page_model.cpp
    row_cursor.cpp
    selection_model.cpp
    sort_state.cpp)

target_include_directories(tessera_data_grid PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_data_grid PUBLIC cxx_std_23)
